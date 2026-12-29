#!/usr/bin/env python3
"""Check the active RX audio graph against the P4 V7 capture path offline."""

import argparse
import json
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[3]
RX_APP = "SDK/apps/wireless_mic"
V7 = "SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL"
# Validate each endpoint independently against the shared nets in SCH_screen_v7.
NETS = {"SCLK": ("IO_PORTA_02", 43), "LRCK": ("IO_PORTA_00", 42), "DATA": ("IO_PORTB_11", 41)}


def expect(label, actual, expected):
    if actual != expected or type(actual) is not type(expected):
        raise ValueError(f"{label} expected {expected!r}, got {actual!r}")


def only(items, label):
    items = list(items)
    expect(f"{label} count", len(items), 1)
    return items[0]


def git(repo, *args):
    return subprocess.check_output(["git", "-C", repo, *args], encoding="utf-8", timeout=15)


def code(source):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", source, flags=re.S)


def require_code(label, source, *fragments):
    compact = re.sub(r"\s+", "", code(source))
    for fragment in fragments:
        if re.sub(r"\s+", "", fragment) not in compact:
            raise ValueError(f"{label} is missing {fragment}")


def macros(source, expected):
    source = code(source)
    for name, value in expected.items():
        actual = only(re.findall(rf"^[ \t]*#define[ \t]+{name}[ \t]+(.+)$", source, re.M), name)
        expect(name, actual.strip(), str(value))


def fields(items):
    """Walk only JLStudio form children, excluding dropdown choices."""
    for item in items:
        config = item["__config__"]
        if "defaultValue" in config:
            yield item.get("id"), config["defaultValue"]
        yield from fields(config.get("children", []))


def form_value(items, field_id):
    return only((value for key, value in fields(items) if key == field_id), field_id)


def flow_parameter(node, tab, field_id):
    mode = only((m for m in node["configs"]["list"] if m["modeId"] == tab), node["name"])
    expect(node["name"] + " bypass", mode["bypass"], False)
    active = only((v for v in mode["list"] if v["enable"] and
                   (not mode["current"] or v["name"] == mode["current"])), node["name"])
    expect(node["name"] + " parameter bypass", active.get("bypass", False), False)
    return only((f["value"] for group in active["data"] for f in group["list"]
                 if f["id"] == field_id), node["name"] + "/" + field_id)


def check_flow(flow, generated):
    expect("RX audio flow enabled", flow["enable"], True)
    expect("RX audio bit width", flow["bitWidth"], 16)
    group = only((g for g in flow["childrenGroup"] if g["select"]), "selected RX flow")
    tab = group["curTab"]
    only((t for t in group["tabs"] if t["id"] == tab and not t["disable"]), "active parameter tab")
    cells = [c for c in flow["nodeData"]["cells"] if c["data"]["itemId"] == group["id"]]
    nodes = {c["id"]: c for c in cells if c["shape"] != "edge"}
    edges = [c for c in cells if c["shape"] == "edge"]
    # Check actual edges and ports independently of canvas layout and JSON order.
    path = ["2DFB", "1A85", "A576", "74E3", "DA15", "69A5"]
    expect("RX active node count", len(nodes), len(path))
    expect("RX edge count", len(edges), len(path) - 1)
    index = {}
    for key, cell in nodes.items():
        node = cell["data"]
        uuid = f"{int(node['uuid'], 16):04X}"
        index[uuid] = key
        macros(generated, {f"TCFG_AUDIO_EFX_{uuid}_RUN_MODE": "EFx_BW_16t16"})
        if node.get("marco"):
            macros(generated, {node["marco"]: 1})
    expect("RX node UUIDs", sorted(index), sorted(path))
    for prev, nxt in zip(path, path[1:]):
        edge = only((e for e in edges if e["source"]["cell"] == index[prev]), prev + " output")
        expect(prev + " downstream node", edge["target"]["cell"], index[nxt])
        for side, direction in (("source", "out"), ("target", "in")):
            endpoint = edge[side]
            ports = nodes[endpoint["cell"]]["ports"]["items"]
            only((p for p in ports if p["group"] == direction and p["id"] == endpoint["port"]),
                 f"{prev} -> {nxt} {direction}")
    source, expand, output = (nodes[index[k]]["data"] for k in ("2DFB", "DA15", "69A5"))
    expect("Wireless source", source["configs"]["name"], "LE_Audio_Sink0")
    expect("Channel expansion", flow_parameter(expand, tab, "id_1675923289365_0"), 0)
    expect("Output node", output["configs"]["name"], "WL_IIS0_TX")
    expect("Output data channel", flow_parameter(output, tab, "id_1692607324680_1"), 1)
    print(f"RX flow {group['id']} uses LE_Audio_Sink0 -> decode -> sync -> volume -> "
          "channel expansion -> IIS0_TX")


def check_rx(read):
    project = json.loads(read("project.jlproj"))
    expect("JLStudio project", project["sdk"], "wireless_mic")
    files = {f["fileName"].replace("\\", "/"): f["binName"]
             for item in project["tabform"] for f in item.get("files", [item])}

    # JLStudio localizes file names and labels. Resolve the resources by their
    # output binaries and stable field IDs from the V7 RX project (8104d2ad).
    def resources(binary):
        return (json.loads(read(path)) for path, out in files.items() if out == binary)

    board = only(resources("boardcfg.bin"), "RX board form")["fields"]
    audio = only(resources("audiocfg.bin"), "RX audio form")["fields"]
    role_id = "id_1692095599714_3"
    lea = only((form["fields"] for form in resources("leacfg.bin")
                if any(key == role_id for key, _ in fields(form["fields"]))), "LE audio form")
    flow = only((graph for graph in resources("stream.bin")
                 if graph["name"] == "pipeline-mic_effect"), "microphone flow")
    cfg = RX_APP + "/board/br56/"
    generated = read(cfg + "jlstream_node_cfg.h")
    check_flow(flow, generated)
    macros(generated, {"TCFG_IIS_NODE_ENABLE": 1, "TCFG_TDM_TX_NODE_ENABLE": 0,
                       "TCFG_AUDIO_BIT_WIDTH": 0})
    sdk = read(cfg + "sdk_config.h")
    for field_id, key, value in (
        (role_id, "LEA_BIG_FIX_ROLE", "LEA_ROLE_AS_RX"),
        ("id_1741059966179_0", "WIRELESS_MIC_PRODUCT_MODE", "WIRELES_MIC_1T1R_MODE"),
        ("id_1692263983299_0", "LE_AUDIO_CODEC_TYPE", "0xA000000"),
        ("id_1692096576011_6", "LE_AUDIO_CODEC_CHANNEL", 1),
        ("id_1702974712074_0", "LEA_RX_DEC_OUTPUT_CHANNEL", 37),
        ("id_1692096244058_4", "LE_AUDIO_CODEC_FRAME_LEN", 100),
        ("id_1693904149993_1", "LE_AUDIO_CODEC_SAMPLERATE", 32000),
    ):
        expect(key, form_value(lea, field_id), value)
        macros(sdk, {key: value.lower() if key == "LE_AUDIO_CODEC_TYPE" else value})
    rate = form_value(audio, "id_1683874753190_1")
    expect("RX global sample rate", rate, 32000)
    macros(sdk, {"TCFG_AUDIO_GLOBAL_SAMPLE_RATE": rate, "TCFG_LE_AUDIO_APP_CONFIG": "LE_AUDIO_JL_BIS_RX_EN"})

    alink = only((f["__config__"]["children"] for f in board
                  if f["__config__"]["componentName"].startswith("ALINK0/")), "ALINK0")
    expect("IIS module", form_value(alink, "id_1692610318113_1"), 0)
    expect("RX master mode", form_value(alink, "id_1692610318113_2"), 0)
    enable_fields = ("id_1692669954967_32", "id_1692670019995_34",
                     "id_1692670036159_35", "id_1692670040863_36")
    for i, field_id in enumerate(enable_fields):
        expect(f"ALINK CH{i} enabled", form_value(alink, field_id), int(i == 1))
    expect("ALINK CH1 direction", form_value(alink, "id_1692669671299_6"), 0)
    pins = read(RX_APP + "/include/sv_board_ac710_config.h")
    for field, signal, pin in (("id_1692610318113_5", "SCLK", NETS["SCLK"][0]),
                               ("id_1692610318113_6", "LRCLK", NETS["LRCK"][0]),
                               ("id_1692610318113_8", "DATA", NETS["DATA"][0]),
                               ("id_1692610318113_4", "MCLK", "NO_CONFIG_PORT")):
        expect(signal, form_value(alink, field), pin)
        macros(pins, {f"SV_BOARD_IIS_{signal}_IO": pin})
    driver = read("SDK/interface/media/cpu/br56/asm/audio_link.h")
    macros(driver, {"ALINK_WORK_MODE": "IIS_BASE", "IIS_CH_NUM": 2})
    require_code("BR56 ALINK", driver, "ALINK_DIR_TX = 0u", "typedef enum { ALINK_ROLE_MASTER,")
    require_code("RX IIS node", read("SDK/audio/framework/nodes/iis_node.c"),
                 "hdl->hw_ch_num = IIS_CH_NUM;", "in_fmt->channel_mode = AUDIO_CH_LR;",
                 "params.sr = hdl->sample_rate;", "params.bit_width = hdl->bit_width;",
                 "audio_iis_check_hw_cfg_status(hdl->module_idx, hdl->attr.ch_idx, ALINK_DIR_TX)")
    return rate


def check_p4(build, rate):
    def source(path):
        return (ROOT / "components" / path).read_text(encoding="utf-8")

    expected = {
        "IDF_TARGET": "esp32p4", V7: True, "SLASHVIBE_BOARD_PROFILE_NAME": "real_v7_boe_3_97_no_small",
        "SLASHVIBE_MIC_CONTROL_ENABLE": True, "SLASHVIBE_MIC_AC710_COMPAT": True,
        "SLASHVIBE_MIC_I2S_48K_INPUT": False, "SLASHVIBE_AW_I2S_NUM": 0,
        "SLASHVIBE_SPEAKER_I2S_NUM": 1, "SLASHVIBE_USB_AUDIO_ENABLE": True,
        "SLASHVIBE_USB_AUDIO_SAMPLE_RATE_HZ": rate, "UAC_SAMPLE_RATE": rate,
        "UAC_MIC_CHANNEL_NUM": 1, "UAC_BYTES_PER_SAMPLE": 2, "UAC_BIT_RESOLUTION": 16,
    }
    pins = "boards/v7/Kconfig.pins"
    require_code("V7 pin selection", source("bsp/Kconfig"), f'if {V7} rsource "{pins}" endif')
    kconfig = source("bsp/" + pins)
    for signal, (_, gpio) in NETS.items():
        key = f"SLASHVIBE_AW_I2S_{signal}_GPIO"
        expected[key] = gpio
        block = kconfig.split("config " + key + "\n", 1)[1].split("\n\n", 1)[0]
        expect(key + " default", next(line.strip() for line in block.splitlines()
                                    if line.strip().startswith("default ")), f"default {gpio}")
    if build is not None:
        path = build / "config/sdkconfig.json" if build.is_dir() else build
        config = json.loads(path.read_text(encoding="utf-8"))
        for key, value in expected.items():
            expect(key, config.get(key), value)
        print(f"Verified the generated P4 V7 configuration at {path}")
    else:
        print("No --build supplied. Checking P4 sources and V7 pin defaults only.")

    require_code("P4 I2S RX", source("bsp/src/mic_rx/i2s.c"),
                 "I2S_CHANNEL_DEFAULT_CONFIG(CONFIG_SLASHVIBE_AW_I2S_NUM, I2S_ROLE_SLAVE)",
                 "i2s_new_channel(&channel_config, NULL, &s_i2s_rx)",
                 "I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)",
                 "slot_config.slot_bit_width = I2S_SLOT_BIT_WIDTH_16BIT;",
                 "slot_config.slot_mask = I2S_STD_SLOT_BOTH;", ".mclk = I2S_GPIO_UNUSED,",
                 ".din = CONFIG_SLASHVIBE_AW_I2S_DATA_GPIO,", ".dout = I2S_GPIO_UNUSED,",
                 ".bclk = CONFIG_SLASHVIBE_AW_I2S_SCLK_GPIO,", ".ws = CONFIG_SLASHVIBE_AW_I2S_LRCK_GPIO,",
                 ".bclk_inv = false,", ".ws_inv = false,")
    macros(source("slashvibe_mic_control/include/sv_pcm_frame.h"),
           {"SV_MIC_PCM_RATE_HZ": f"{rate}u", "SV_MIC_PCM_BITS_PER_SAMPLE": "16u"})
    macros(source("slashvibe_mic_control/include/slashvibe_mic_audio.h"),
           {"SLASHVIBE_MIC_AUDIO_SAMPLE_RATE_HZ": "SV_MIC_PCM_RATE_HZ",
            "SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE": "2u"})
    require_code("P4 32 kHz capture", source("sv_mic/src/device/slashvibe_mic_control_runtime.c"),
                 "#else #define MIC_I2S_INPUT_SAMPLES SLASHVIBE_MIC_AUDIO_MONO_SAMPLES "
                 "#define MIC_I2S_INPUT_RATE SLASHVIBE_MIC_AUDIO_SAMPLE_RATE_HZ #endif",
                 "bsp_mic_rx_i2s_init(MIC_I2S_INPUT_RATE, MIC_I2S_INPUT_SAMPLES)",
                 "#else if (slashvibe_mic_audio_extract_left_slots(s_mic_i2s_slot_words,")
    require_code("P4 left slot", source("slashvibe_mic_control/slashvibe_mic_audio.c"),
                 "mono_samples[index] = slot_words[index * SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE];")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rx", type=Path, required=True, help="Local SV_MIC_V2_RX Git checkout")
    parser.add_argument("--ref", default="dev/V7_Adaption", help="RX branch or commit")
    parser.add_argument("--build", type=Path, help="P4 IDF build directory or config/sdkconfig.json")
    args = parser.parse_args()
    try:
        commit = git(args.rx, "rev-parse", "--verify", "--end-of-options", args.ref + "^{commit}").strip()
        print(f"RX {args.rx} @ {commit}, P4 sources in {ROOT}")
        rate = check_rx(lambda path: git(args.rx, "show", f"{commit}:{path}"))
        check_p4(args.build, rate)
    except (ValueError, KeyError, IndexError, StopIteration, OSError, subprocess.SubprocessError) as exc:
        parser.error(f"I2S static check failed: {exc}")
    print("RX IIS0 master CH1 -> P4 I2S0 slave, PB11 -> GPIO41, PA0 -> GPIO42, "
          "PA2 -> GPIO43, no MCLK")
    print("JLA_V2 mono at 32 kHz, 10 ms frames. IIS_BASE uses two 16-bit Philips slots. "
          "P4 reads the left slot.")
    print(f"Expected LRCK {rate} Hz and BCLK {rate * 2 * 16} Hz. Hardware checks still needed "
          "for RX resources and installed firmware, wiring, clock signals and edges, "
          "left/right samples and audio quality.")


if __name__ == "__main__":
    main()
