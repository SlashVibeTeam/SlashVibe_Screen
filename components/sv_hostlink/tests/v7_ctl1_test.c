/* Exercise the production CDC entry point, method table, JSON parser, session
 * cache, single worker and event sender offline. */
#include "ctl1_v7.h"
#include "ctl1_mode.h"
#include "hostlink/ctl1_cdc.h"
#include "hostlink/ctl1_queries.h"
#include "hostlink/ctl1_worker.h"
#include "hostlink/usb_frame_tx.h"
#include "bsp/board_led.h"
#include "bsp/pogo_power.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_action_input_port.h"
#include "slashvibe_boot_health.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_mic_control_runtime.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "sv_mic/sv_mic_hall.h"
#include "sv_ota_inspect.h"
#include "sv_settings.h"
#include "sv_hostlink_maintenance.h"
#include "usb_ota_session_runtime.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t s_now, s_generation;
static unsigned s_sent, s_attempts, s_calls, s_reads;
static char s_last[SV_CTL1_JSON_MAX + 1];
static esp_err_t s_writer, s_transport, s_sample_status;
static uint8_t s_action, s_arg;
static sv_ac710_haptic_custom_t s_custom;
static sv_mic_v7_reply_t s_result;
static sv_mic_imu_snapshot_t s_sample;
static sv_mic_tx_battery_t s_battery;
static bool s_legacy_busy;
static bool s_issued, s_pairing, s_updating, s_disconnect, s_expire, s_late;
static uint32_t s_source = 1, s_mode;
static bool s_simulate;
static uint8_t s_imu_state, s_motor_state, s_calibration;
static unsigned s_op_count[256];
static bool s_timeline;
static void timeline_tick(void);
static void timeline_frame(void);
uint32_t sv_mic_v7_source_generation(void) { return s_source; }
static uint32_t display_session(void) { return s_mode; }

int64_t esp_timer_get_time(void) { return (int64_t)s_now * 1000; }
static uint32_t s_wait_ms;
void usb_cdc_runtime_limit_poll_wait(uint32_t delay_ms)
{
    if (delay_ms < s_wait_ms) {
        s_wait_ms = delay_ms;
    }
}
uint32_t usb_cdc_runtime_connection_generation(void) { return s_generation; }
bool usb_ota_session_runtime_is_active(void) { return s_updating; }
bool slashvibe_rx_uart_ota_bridge_is_active(void) { return false; }
bool slashvibe_tx_usb_ota_bridge_is_active(void) { return false; }
static bool settings_active(void) { return s_legacy_busy || sv_ctl1_tx_active(); }
const sv_hostlink_maintenance_platform_t *sv_hostlink_maintenance_platform(void)
{
    static const sv_hostlink_maintenance_platform_t platform = {
        .settings_command_active = settings_active,
    };
    return &platform;
}

void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *out)
{
    *out = (slashvibe_ac710_pair_runtime_status_t){.active = s_pairing};
}

esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
                                   uint32_t generation, uint32_t timeout_ms,
                                   uint32_t (*current)(void))
{
    assert(address == SV_USB_CONTROL_MESSAGE && timeout_ms == 0);
    assert(generation == s_generation && generation == current());
    assert(size && size < sizeof(s_last) && !memchr(body, 0, size));
    ++s_attempts;
    if (s_writer == ESP_OK) {
        memcpy(s_last, body, size);
        s_last[size] = 0;
        ++s_sent;
        if (s_timeline) {
            timeline_frame();
        }
    }
    return s_writer;
}

static esp_err_t record_exchange(uint8_t action, uint8_t arg,
                                 const slashvibe_mic_exchange_context_t *exchange,
                                 sv_mic_v7_reply_t *reply, bool *issued)
{
    assert(sv_ctl1_tx_active());
    assert(exchange->connection_generation == s_generation && exchange->is_current(s_generation));
    assert(!exchange->is_current(s_generation + 1));
    sv_ctl1_ticket_t ticket;
    uint32_t deadline;
    if (sv_ctl1_worker_ticket(&ticket, &deadline)) {
        assert(exchange->deadline_ms == ticket.started_ms + SV_CTL1_TX_BUDGET_MS);
        assert(exchange->deadline_ms == deadline && s_now - ticket.started_ms < SV_CTL1_TX_BUDGET_MS);
    } else {
        assert(s_simulate && sv_ctl1_mode_pending());
    }
    ++s_calls;
    s_action = action;
    s_arg = arg;
    *issued = s_issued;
    *reply = s_result;
    if (s_simulate) {
        ++s_op_count[action];
        *reply = (sv_mic_v7_reply_t){0};
        switch (action) {
        case 0x20: reply->value = s_imu_state; break;
        case 0x21: reply->value = 1; s_imu_state = 17; break;
        case 0x22: assert(s_calibration >= 100); s_imu_state = 16; break;
        case 0x26: reply->value = s_calibration; break;
        case 0x30: reply->value = s_motor_state; break;
        case 0x31: reply->value = 1; s_motor_state = 18; break;
        case 0x32: s_motor_state = 16; break;
        default: assert(false);
        }
    }
    if (s_timeline) {
        assert(action == SV_AC710_AUX_HAPTIC_PLAY || action == SV_AC710_AUX_HAPTIC_GET_STATE);
        /* Advance the CDC reader while the worker waits for the radio transaction in RUNNING. */
        for (unsigned i = 0; i < 6; ++i) {
            timeline_tick();
        }
    }
    if (s_disconnect) {
        ++s_generation;
        usb_ctl1_reset();
        assert(!exchange->is_current(exchange->connection_generation));
    } else if (s_late) {
        s_now = exchange->deadline_ms;
    } else if (s_expire) {
        s_now = exchange->deadline_ms;
        assert(!usb_ctl1_poll());
        assert(!exchange->is_current(s_generation));
    }
    return s_transport;
}

esp_err_t sv_mic_v7_exchange(uint8_t action, uint8_t arg,
                             const slashvibe_mic_exchange_context_t *exchange,
                             sv_mic_v7_reply_t *reply, bool *issued)
{
    assert(action != SV_AC710_AUX_HAPTIC_PLAY_CUSTOM);
    return record_exchange(action, arg, exchange, reply, issued);
}

esp_err_t sv_mic_v7_play_custom(const sv_ac710_haptic_custom_t *custom,
                                const slashvibe_mic_exchange_context_t *exchange,
                                sv_mic_v7_reply_t *reply, bool *issued)
{
    assert(sv_ac710_haptic_custom_valid(custom));
    s_custom = *custom;
    return record_exchange(SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, exchange, reply, issued);
}

esp_err_t sv_mic_imu_read(sv_mic_imu_snapshot_t *out)
{
    ++s_reads;
    *out = s_sample;
    out->source = s_source;
    return s_sample_status;
}

/* Hardware status, device settings and OTA stubs satisfy the linker without generating events. */
esp_err_t sv_mic_tx_battery_read(sv_mic_tx_battery_t *out)
{
    *out = s_battery;
    return ESP_OK;
}
esp_err_t sv_mic_tx_hall_read(sv_mic_tx_hall_t *out) { (void)out; return ESP_FAIL; }
esp_err_t sv_mic_rx_uart_stats(sv_mic_rx_uart_stats_t *out) { (void)out; return ESP_FAIL; }
static sv_mic_capture_stats_t s_capture;
esp_err_t sv_mic_capture_stats(sv_mic_capture_stats_t *out)
{
    *out = s_capture;
    return ESP_OK;
}
esp_err_t sv_ota_inspect(sv_ota_inspection_t *out) { (void)out; return ESP_FAIL; }
esp_err_t board_led_get_status(board_led_status_t *out) { (void)out; return ESP_FAIL; }
void board_pogo_power_get_status(board_pogo_power_status_t *out) { (void)out; assert(false); }
void sv_boot_health_get_status(sv_boot_health_status_t *out) { (void)out; assert(false); }
void slashvibe_action_input_port_snapshot(slashvibe_action_input_port_snapshot_t *out)
{
    (void)out;
    assert(false);
}
void slashvibe_hostlink_get_runtime_stats(slashvibe_hostlink_runtime_stats_t *out)
{
    (void)out;
    assert(false);
}
const char *sv_settings_persistence_name(sv_settings_persistence_t state)
{
    (void)state;
    return "unknown";
}
esp_err_t sv_settings_read_view(sv_settings_view_t *out, uint32_t timeout_ms)
{
    (void)out;
    (void)timeout_ms;
    return ESP_FAIL;
}
sv_settings_sync_status_t sv_settings_apply_deferred(uint32_t revision, uint32_t mask,
                                                      const sv_settings_t *patch,
                                                      sv_settings_view_t *out)
{
    (void)revision;
    (void)mask;
    (void)patch;
    (void)out;
    assert(false);
    return SV_SETTINGS_SYNC_BUSY;
}

static bool no(void) { return false; }
static bool yes(void) { return true; }
static const char *reset_name(void) { return "host"; }

static void feed(const char *json)
{
    usb_ctl1_receive((const uint8_t *)json, strlen(json));
}

static void request(unsigned id, const char *method, const char *args)
{
    char json[256];
    int n = snprintf(json, sizeof(json),
        "{\"id\":%u,\"target\":\"TX\",\"method\":\"%s\",\"args\":%s}", id, method, args);
    assert(n > 0 && (size_t)n < sizeof(json));
    feed(json);
}

static void hello(void)
{
    unsigned before = s_sent;
    feed("{\"id\":1,\"target\":\"ESP32P4\",\"method\":\"sys.protocol.hello\",\"args\":{}}");
    assert(s_sent == before + 1 && strstr(s_last, "\"board\":\"real_v7_boe_3_97_no_small\""));
}

static void fresh_binding(void)
{
    ++s_generation;
    usb_ctl1_reset();
    hello();
}

static void expect(const char *json)
{
    if (strcmp(json, s_last)) {
        fprintf(stderr, "expected %s\nreceived %s\n", json, s_last);
        assert(false);
    }
}

static void expect_tx(unsigned id, const char *method, const char *body)
{
    char json[SV_CTL1_JSON_MAX + 1];
    bool error = body[0] != '{';
    bool retry = !strcmp(body, "timeout") || !strcmp(body, "busy") || !strcmp(body, "unavailable");
    char code[128];
    if (error) {
        snprintf(code, sizeof(code), "{\"code\":\"%s\",\"retryable\":%s}", body,
                 retry ? "true" : "false");
    }
    snprintf(json, sizeof(json), "{\"id\":%u,\"target\":\"TX\",\"method\":\"%s\",\"%s\":%s}",
             id, method, error ? "error" : "ok", error ? code : body);
    expect(json);
}

static void exchange(unsigned id, const char *method, const char *args, const char *body)
{
    unsigned before = s_sent;
    request(id, method, args);
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    expect_tx(id, method, body);
}

static void test_methods(void)
{
    fresh_binding();
    const struct {
        const char *method, *args;
        uint8_t action, arg;
        uint16_t value;
        const char *body;
    } vectors[] = {
        {"diag.cursor.read", "{\"channel\":1}", 0x4f, 1, 0, "{\"channel\":1,\"cursor\":0}"},
        {"diag.cursor.read", "{\"channel\":5}", 0x4f, 5, 65535, "{\"channel\":5,\"cursor\":65535}"},
        {"diag.cursor.read", "{\"channel\":6}", 0x4f, 6, 42, "{\"channel\":6,\"cursor\":42}"},
        {"diag.link.ping", "{}", 0x1e, 0, 0, "{\"token\":42}"},
        {"settings.led.read", "{}", 0x40, 0, 0x10, "{\"enabled\":false}"},
        {"settings.led.set", "{\"enabled\":true}", 0x41, 1, 0x11, "{\"enabled\":true}"},
        {"settings.led.set", "{\"enabled\":false}", 0x41, 0, 0x10, "{\"enabled\":false}"},
        {"settings.haptic.read", "{}", 0x33, 0xff, 0x10, "{\"enabled\":false}"},
        {"settings.haptic.read", "{}", 0x33, 0xff, 0x11, "{\"enabled\":true}"},
        {"settings.haptic.set", "{\"enabled\":false}", 0x33, 0, 0x10, "{\"enabled\":false}"},
        {"settings.haptic.set", "{\"enabled\":true}", 0x33, 1, 0x11, "{\"enabled\":true}"},
        {"settings.inactivity.set", "{\"minutes\":0}", 0x18, 0, 0, "{\"minutes\":0}"},
        {"settings.inactivity.set", "{\"minutes\":255}", 0x18, 255, 255, "{\"minutes\":255}"},
        {"settings.inactivity.read", "{}", 0x16, 0, 30, "{\"minutes\":30}"},
        {"status.voltage.read", "{}", 0x14, 0, 4000, "{\"valid\":true,\"voltage_mv\":4000}"},
        {"status.voltage.read", "{}", 0x14, 0, 65535, "{\"valid\":false}"},
        {"haptic.effect.play", "{\"effect\":1}", 0x31, 1, 1, "{\"result\":1}"},
        {"haptic.effect.play", "{\"effect\":4}", 0x31, 4, 1, "{\"result\":1}"},
        {"haptic.effect.stop", "{}", 0x32, 0, 0, "{\"result\":0}"},
        {"haptic.effect.read", "{}", 0x30, 0, 0x14, "{\"result\":20}"},
        {"imu.stream.open", "{}", 0x21, 0, 1, "{\"result\":1}"},
        {"imu.stream.read", "{}", 0x20, 0, 0x12, "{\"result\":18}"},
        {"imu.stream.close", "{}", 0x22, 0, 0, "{\"result\":0}"},
        {"imu.calibration.start", "{}", 0x23, 0, 0, "{\"result\":0}"},
        {"imu.calibration.restart", "{}", 0x24, 0, 1, "{\"result\":1}"},
        {"imu.calibration.read", "{}", 0x26, 0, 101, "{\"result\":101}"},
        {"imu.calibration.cancel", "{}", 0x25, 0, 0, "{\"result\":0}"},
    };
    unsigned id = 2;
    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); ++i) {
        unsigned calls = s_calls;
        s_result = (sv_mic_v7_reply_t){.value = vectors[i].value, .transaction = 42};
        exchange(id++, vectors[i].method, vectors[i].args, vectors[i].body);
        assert(s_calls == calls + 1 && s_action == vectors[i].action && s_arg == vectors[i].arg);
    }

    s_result = (sv_mic_v7_reply_t){.value = 83, .flags = 67};
    exchange(id++, "status.battery.refresh", "{}", "{\"valid\":true,\"percent\":83,\"flags\":67}");
    assert(s_action == 0x11 && s_arg == 0);
    s_result = (sv_mic_v7_reply_t){.value = 255, .flags = 2};
    exchange(id++, "status.battery.refresh", "{}", "{\"valid\":false,\"flags\":2}");
    unsigned calls = s_calls;
    exchange(id++, "status.battery.refresh", "{\"seq\":1}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{\"channel\":3}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{\"channel\":257}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{\"channel\":6,\"tag\":1}", "invalid_argument");
    exchange(id++, "settings.led.set", "{\"enabled\":1}", "invalid_argument");
    exchange(id++, "settings.led.set", "{\"enabled\":true,\"x\":0}", "invalid_argument");
    exchange(id++, "settings.haptic.read", "{\"enabled\":true}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{\"enabled\":255}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{\"enabled\":\"false\"}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{\"enabled\":false,\"x\":0}", "invalid_argument");
    exchange(id++, "settings.inactivity.set", "{\"minutes\":256}", "invalid_argument");
    exchange(id++, "settings.inactivity.set", "{\"minutes\":4294967296}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{\"effect\":0}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{\"effect\":5}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{\"effect\":\"1\"}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{}", "invalid_argument");
    exchange(id++, "imu.stream.open", "{\"rate_hz\":52}", "invalid_argument");
    exchange(id++, "imu.sample.read", "{\"index\":0}", "invalid_argument");
    exchange(id++, "imu.sample.changed", "{}", "unsupported_method");
    exchange(id++, "status.hall.read", "{}", "unsupported_method");
    assert(s_calls == calls);
    puts("PASS V7 method routing, payloads and argument bounds");
}

static void test_haptic_discovery(void)
{
    fresh_binding();
    const char *entries[] = {
        "{\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\"}",
        "{\"target\":\"TX\",\"method\":\"haptic.custom.play\"}",
        "{\"target\":\"TX\",\"method\":\"settings.haptic.read\"}",
        "{\"target\":\"TX\",\"method\":\"settings.haptic.set\"}",
    };
    uint32_t cursor = 0;
    unsigned found = 0;
    for (unsigned id = 2; ; ++id) {
        char request_json[128];
        snprintf(request_json, sizeof(request_json),
                 "{\"id\":%u,\"target\":\"ESP32P4\",\"method\":\"sys.protocol.list\","
                 "\"args\":{\"cursor\":%u}}", id, (unsigned)cursor);
        feed(request_json);
        sv_ctl1_value_t reply = {s_last, strlen(s_last)};
        sv_ctl1_value_t ok = sv_ctl1_json_member(reply, "ok");
        assert(ok.size);
        for (unsigned i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i) {
            if (strstr(s_last, entries[i])) {
                assert(i == found);
                ++found;
            }
        }
        sv_ctl1_value_t next = sv_ctl1_json_member(ok, "next_cursor");
        if (!next.size) {
            break;
        }
        uint32_t previous = cursor;
        assert(sv_ctl1_json_uint(next, &cursor) && cursor > previous && id < 32);
    }
    assert(found == sizeof(entries) / sizeof(entries[0]));
    puts("PASS IMU diagnostics and haptic TX methods discoverable across protocol pages");
}

static void test_haptic(void)
{
    fresh_binding();
    const char *play = "haptic.custom.play";
    const char *minimum = "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,"
                          "\"count\":1,\"interval_ms\":0}";
    const char *maximum = "{\"strength\":100,\"frequency_hz\":185,\"duration_ms\":45,"
                          "\"count\":3,\"interval_ms\":250}";
    const char *reordered = "{\"count\":3,\"interval_ms\":250,\"duration_ms\":45,"
                            "\"strength\":100,\"frequency_hz\":185}";
    const char *accepted = "{\"result\":1}";
    unsigned calls = s_calls;
    s_result = (sv_mic_v7_reply_t){.value = 1};
    exchange(2, play, minimum, accepted);
    assert(s_action == 0x34 && s_custom.strength == 1 && s_custom.frequency_hz == 165 &&
           s_custom.duration_ms == 10 && s_custom.count == 1 && s_custom.interval_ms == 0);
    request(3, play, maximum);
    request(3, play, reordered);
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll());
    expect_tx(3, play, accepted);
    assert(s_action == 0x34 && s_custom.strength == 100 && s_custom.frequency_hz == 185 &&
           s_custom.duration_ms == 45 && s_custom.count == 3 && s_custom.interval_ms == 250);
    exchange(3, play, reordered, accepted);
    exchange(3, play, minimum, "id_reused");
    assert(s_calls == calls + 2);

    s_result.error = 0x85;
    exchange(4, play, minimum, "haptic_disabled");
    s_result.error = 0;
    s_transport = ESP_ERR_TIMEOUT;
    exchange(5, play, minimum, "timeout");
    s_issued = true;
    exchange(6, play, minimum, "outcome_unknown");
    exchange(6, play, minimum, "outcome_unknown");
    assert(s_calls == calls + 5);
    exchange(7, "settings.haptic.read", "{}", "timeout");
    exchange(8, "settings.haptic.set", "{\"enabled\":false}", "outcome_unknown");
    s_transport = ESP_OK;
    s_late = true;
    s_result.value = 0x11;
    exchange(9, "settings.haptic.read", "{}", "timeout");
    exchange(10, "settings.haptic.set", "{\"enabled\":true}", "outcome_unknown");
    s_late = s_issued = false;
    s_result.value = 1;

    const char *invalid[] = {
        "{}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"raw\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"interval_ms\":0,\"tid\":1}",
        "{\"strength\":257,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":\"165\",\"duration_ms\":10,\"count\":1,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":9,\"count\":1,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":true,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"interval_ms\":45}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":2,\"interval_ms\":44}",
    };
    calls = s_calls;
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        exchange(11 + i, play, invalid[i], "invalid_argument");
    }
    assert(s_calls == calls);
    puts("PASS haptic switch and custom play, bounds, exact replay and issued timeout semantics");
}

static void test_errors(void)
{
    fresh_binding();
    const struct {
        uint8_t error;
        const char *code;
    } errors[] = {
        {1, "invalid_argument"}, {2, "apply_failed"}, {3, "persist_failed"},
        {0x80, "invalid_argument"}, {0x81, "unsupported_method"}, {0x82, "busy"},
        {0x83, "device_failed"}, {0x84, "stale_transaction"}, {0x85, "haptic_disabled"},
        {0xfe, "invalid_response"},
    };
    unsigned id = 2;
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        s_result.error = errors[i].error;
        if (s_result.error < 4) {
            exchange(id++, "settings.inactivity.set", "{\"minutes\":1}", errors[i].code);
        } else {
            exchange(id++, "haptic.effect.play", "{\"effect\":1}", errors[i].code);
        }
    }
    s_result = (sv_mic_v7_reply_t){0};
    unsigned calls = s_calls;
    s_legacy_busy = true;
    exchange(id++, "settings.led.read", "{}", "busy");
    s_legacy_busy = false;
    s_pairing = true;
    exchange(id++, "imu.stream.close", "{}", "busy");
    s_pairing = false;
    s_updating = true;
    exchange(id++, "settings.led.read", "{}", "busy");
    s_updating = false;
    assert(s_calls == calls);

    s_transport = ESP_ERR_INVALID_STATE;
    exchange(id++, "imu.stream.close", "{}", "busy");
    s_transport = ESP_FAIL;
    exchange(id++, "imu.stream.close", "{}", "unavailable");
    s_transport = ESP_ERR_TIMEOUT;
    exchange(id++, "imu.calibration.restart", "{}", "timeout");
    s_issued = true;
    exchange(id++, "status.battery.refresh", "{}", "timeout");
    exchange(id++, "diag.cursor.read", "{\"channel\":5}", "timeout");
    exchange(id++, "imu.stream.read", "{}", "timeout");
    exchange(id++, "imu.calibration.restart", "{}", "outcome_unknown");
    s_transport = ESP_ERR_INVALID_STATE;
    exchange(id++, "imu.stream.open", "{}", "outcome_unknown");
    s_issued = false;
    s_transport = ESP_OK;
    puts("PASS device errors, maintenance exclusion and issued/unissued errors");
}

static void test_replay_and_deadline(void)
{
    fresh_binding();
    const char *play = "haptic.effect.play";
    const char *arg = "{\"effect\":2}";
    const char *reordered =
        "{ \"args\": {\"effect\": 2}, \"target\":\"TX\", \"method\":\"haptic.effect.play\",\"id\":2}";
    unsigned before = s_sent;
    unsigned calls = s_calls;
    s_result.value = 1;
    request(2, play, arg);
    feed(reordered);
    assert(s_sent == before && s_calls == calls && sv_ctl1_tx_active());
    request(2, play, "{\"effect\":1}");
    expect_tx(2, play, "id_reused");
    request(3, "imu.stream.open", "{}");
    expect_tx(3, "imu.stream.open", "busy");
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll());
    expect_tx(2, play, "{\"result\":1}");
    feed(reordered);
    expect_tx(2, play, "{\"result\":1}");
    request(2, play, "{\"effect\":3}");
    expect_tx(2, play, "id_reused");
    assert(!sv_ctl1_tx_active() && s_calls == calls + 1 && s_sent == before + 5);

    /* A queued job expires before it starts, even when the 32-bit clock wraps. */
    s_now = UINT32_MAX - 100;
    request(4, play, arg);
    s_now += SV_CTL1_TX_BUDGET_MS - 1;
    assert(!usb_ctl1_poll() && sv_ctl1_tx_active());
    ++s_now;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_active());
    expect_tx(4, play, "timeout");
    sv_ctl1_worker_run_one();
    assert(s_calls == calls + 1);

    /* CDC cancels a dispatched job at its deadline. Late success must preserve the unknown outcome. */
    s_issued = s_expire = true;
    exchange(5, play, arg, "outcome_unknown");
    s_expire = s_issued = false;
    exchange(5, play, arg, "outcome_unknown");
    assert(s_calls == calls + 2);
    s_expire = true;
    exchange(6, "status.battery.refresh", "{}", "timeout");
    exchange(7, "imu.stream.read", "{}", "timeout");
    s_expire = false;
    s_late = true;
    exchange(8, "diag.cursor.read", "{\"channel\":6}", "timeout");
    exchange(9, play, arg, "outcome_unknown");
    s_late = false;
    puts("PASS normalized duplicate IDs, queue timeout and late worker result");
}

static void test_pending_replay(void)
{
    fresh_binding();
    const char *method = "status.battery.refresh";
    const char *body = "{\"valid\":true,\"percent\":57,\"flags\":1}";
    unsigned before = s_sent;
    unsigned calls = s_calls;
    uint32_t failures = usb_ctl1_tx_failures();
    s_result = (sv_mic_v7_reply_t){.value = 57, .flags = 1};
    s_writer = ESP_ERR_NOT_FINISHED;
    request(2, method, "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    for (unsigned i = 0; i < 2; ++i) {
        s_now += 80;
        request(2, method, "{}");
    }
    assert(s_sent == before && usb_ctl1_tx_failures() == failures);
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    expect_tx(2, method, body);
    exchange(2, method, "{}", body);
    assert(s_calls == calls + 1);
    exchange(3, method, "{}", body);
    assert(s_calls == calls + 2);

    /* Replays must not extend the original reply's 250 ms deadline. */
    s_writer = ESP_ERR_NOT_FINISHED;
    request(3, method, "{}");
    s_now += 249;
    request(3, method, "{}");
    ++s_now;
    assert(!usb_ctl1_poll() && usb_ctl1_tx_failures() == failures + 1);
    s_writer = ESP_OK;
    exchange(3, method, "{}", body);
    assert(s_calls == calls + 2);

    /* A worker reserves the second slot. Once full, both replies can be replayed. */
    before = s_sent;
    s_writer = ESP_ERR_NOT_FINISHED;
    request(3, method, "{}");
    request(4, method, "{}");
    assert(sv_ctl1_tx_active());
    request(3, method, "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    request(4, method, "{}");
    request(3, method, "{}");
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == before + 2 && s_calls == calls + 3);
    expect_tx(4, method, body);

    /* A conflicting request has the same ID but needs its own error reply. */
    s_writer = ESP_ERR_NOT_FINISHED;
    request(4, method, "{}");
    request(4, method, "{\"seq\":1}");
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == before + 4 && s_calls == calls + 3);
    expect_tx(4, method, "id_reused");
    puts("PASS pending reply deduplication, writer recovery and original deadline");
}

static void test_generation(void)
{
    fresh_binding();
    s_result = (sv_mic_v7_reply_t){.value = 1};
    unsigned before = s_sent;
    unsigned calls = s_calls;
    request(2, "imu.stream.open", "{}");
    ++s_generation;
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == before && s_calls == calls);
    usb_ctl1_reset();
    request(2, "imu.stream.open", "{}");
    expect_tx(2, "imu.stream.open", "unavailable");
    hello();

    s_disconnect = true;
    before = s_sent;
    request(2, "imu.stream.open", "{}");
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == before && !sv_ctl1_tx_active());
    s_disconnect = false;
    hello();
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    assert(s_calls == calls + 2);
    puts("PASS stale generation dropped before and during TX exchange");
}

static void test_i2s(void)
{
    fresh_binding();
    s_capture = (sv_mic_capture_stats_t){
        .generation = 7, .input_rate_hz = 32000, .i2s_frames = 320000,
    };
    feed("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"args\":{}}");
    expect("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"ok\":"
           "{\"generation\":7,\"rate_hz\":32000,\"frames\":320000,\"timeouts\":0,\"errors\":0}}");
    s_capture.window = (sv_mic_i2s_window_t){
        .duration_us = 500000, .frames = 16000, .dma_hz = 32000, .age_ms = 3,
        .left_peak = 36, .right_peak = 36, .left_rms_milli = 1200, .right_rms_milli = 1200,
    };
    feed("{\"id\":3,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"args\":{}}");
    expect("{\"id\":3,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"ok\":"
           "{\"generation\":7,\"rate_hz\":32000,\"frames\":320000,\"timeouts\":0,\"errors\":0,"
           "\"window\":{\"duration_us\":500000,\"frames\":16000,\"dma_hz\":32000,\"age_ms\":3,"
           "\"left_peak\":36,\"right_peak\":36,\"left_rms_milli\":1200,\"right_rms_milli\":1200,"
           "\"different_frames\":0}}}");
    char small[100];
    assert(strcmp(sv_ctl1_i2s(NULL, (sv_ctl1_value_t){"{}", 2}, small, sizeof(small)),
                  "too_large") == 0);
    puts("PASS I2S capture window and legacy response");
}

static void test_battery(void)
{
    fresh_binding();
    s_battery = (sv_mic_tx_battery_t){
        .sample = {.freshness = SV_MIC_FRESH, .age_ms = 9},
        .valid = true, .percent = 87, .external_power = true, .flags = 3,
    };
    request(2, "status.battery.read", "{}");
    assert(strstr(s_last, "\"flags\":3,") && strstr(s_last, "\"percent\":87,"));
    s_now += 250;
    assert(!usb_ctl1_poll() && strstr(s_last, "status.battery.changed"));
    unsigned before = s_sent;
    s_now += 250;
    assert(!usb_ctl1_poll() && s_sent == before);
    s_battery.flags |= 64;
    s_now += 250;
    assert(!usb_ctl1_poll() && s_sent == before + 1 && strstr(s_last, "\"flags\":67,"));
    s_battery = (sv_mic_tx_battery_t){0};
    puts("PASS battery flags and weak external power change");
}

static void test_samples(void)
{
    fresh_binding();
    s_sample = (sv_mic_imu_snapshot_t){0};
    exchange(2, "imu.sample.read", "{}", "{\"freshness\":\"no_sample\"}");
    s_sample_status = ESP_FAIL;
    exchange(3, "imu.sample.read", "{}", "unavailable");
    s_sample_status = ESP_OK;
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH, .age_ms = 5},
        .axes = {.sequence = 255, .ax = INT16_MIN, .ay = 0, .az = INT16_MAX,
                 .gx = -1250, .gy = 24, .gz = -1},
        .received = 51, .gaps = 2, .streaming = true, .stream_generation = s_generation - 1,
    };
    const char *body = "{\"freshness\":\"fresh\",\"age_ms\":5,\"sample_sequence\":255,"
        "\"received\":51,\"gaps\":2,\"ax\":-32768,\"ay\":0,\"az\":32767,"
        "\"gx\":-1250,\"gy\":24,\"gz\":-1}";
    exchange(4, "imu.sample.read", "{}", "{\"freshness\":\"no_sample\"}");
    unsigned before = s_sent;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before); /* A previous session opened the stream. */
    s_sample.stream_generation = s_generation;
    s_now += 20;
    s_writer = ESP_ERR_NOT_FINISHED;
    unsigned attempts = s_attempts;
    assert(!usb_ctl1_poll() && s_attempts == attempts + 1 && s_sent == before);
    s_writer = ESP_OK;
    ++s_now;
    assert(!usb_ctl1_poll() && s_attempts == attempts + 1);
    ++s_now;
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    char expected[512];
    snprintf(expected, sizeof(expected),
             "{\"id\":0,\"target\":\"TX\",\"method\":\"imu.sample.changed\",\"seq\":1,\"event\":%s}",
             body);
    expect(expected);
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 1); /* Suppress duplicate samples. */

    /* Empty polls preserve the send opportunity. Samples can flow while PING
     * is pending but must yield to a blocked reply. */
    ++s_now;
    s_sample.received = 52;
    unsigned reads = s_reads;
    request(5, "diag.link.ping", "{}");
    assert(!usb_ctl1_poll() && s_reads == reads + 1 && s_sent == before + 2);
    assert(strstr(s_last, "\"seq\":2,\"event\":") && strstr(s_last, "\"received\":52,"));
    s_writer = ESP_ERR_NOT_FINISHED;
    s_result.transaction = 8;
    sv_ctl1_worker_run_one();
    s_now += 20;
    assert(usb_ctl1_poll() && s_reads == reads + 1 && s_sent == before + 2);
    s_sample.received = 54;
    s_writer = ESP_OK;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 4);
    assert(strstr(s_last, "\"seq\":3,\"event\":") && strstr(s_last, "\"received\":54,"));
    feed("{\"id\":6,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"streaming\":true,\"received\":54,\"gaps\":2,"));
    assert(strstr(s_last, "\"published\":3,\"coalesced\":1,\"usb_busy\":1,"));
    assert(strstr(s_last, "\"max_interval_ms\":40"));

    s_sample.stamp.freshness = SV_MIC_STALE;
    s_sample.received = 55;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 5);
    s_sample.stamp.freshness = SV_MIC_FRESH;
    fresh_binding();
    before = s_sent;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before);
    s_sample.stream_generation = s_generation;
    s_sample.streaming = false;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before);
    s_sample.streaming = true;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 1 && strstr(s_last, "\"seq\":1,\"event\":"));

    /* A partial frame invalidates the session until the next CDC connection. */
    const uint32_t failures = usb_ctl1_tx_failures();
    ++s_sample.received;
    s_writer = ESP_FAIL;
    s_now += 20;
    assert(!usb_ctl1_poll() && usb_ctl1_tx_failures() == failures + 1);
    s_writer = ESP_OK;
    s_now += 20;
    request(2, "imu.sample.read", "{}");
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    fresh_binding();
    assert(s_sent == before + 2);
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS signed IMU snapshots, fresh generation, bounded retry and writer backpressure");
}

static void test_imu_jitter(void)
{
    const struct {
        unsigned pending, interval, age;
        bool recover;
    } cases[] = {
        {2, 39, 39, true}, {2, 59, 40, true}, {2, 59, 41, false},
        {2, 60, 20, false}, {2, 61, 20, false}, {3, 39, 20, false},
        {10, 39, 1, false}, {10, 200, 1, false},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fresh_binding();
        s_now = UINT32_MAX - 20;
        s_sample = (sv_mic_imu_snapshot_t){
            .stamp = {.freshness = SV_MIC_FRESH}, .streaming = true,
            .stream_generation = s_generation, .received = UINT32_MAX - 1u,
        };
        unsigned sent = s_sent;
        assert(!usb_ctl1_poll() && s_sent == ++sent);
        s_sample.received += cases[i].pending;
        s_sample.has_previous = true;
        s_sample.previous = (sv_ac710_imu_sample_t){.sequence = 255, .ax = -123};
        s_sample.previous_age_ms = cases[i].age;
        s_sample.axes.ax = 456;
        s_now += cases[i].interval;
        s_wait_ms = 10;
        assert(!usb_ctl1_poll() && s_sent == ++sent);
        if (cases[i].recover) {
            assert(s_wait_ms == 1 && strstr(s_last, "\"ax\":-123,"));
            assert(strstr(s_last, "\"sample_sequence\":255,\"received\":4294967295,"));
            ++s_now;
            assert(!usb_ctl1_poll() && s_sent == ++sent);
        }
        assert(strstr(s_last, "\"ax\":456,"));
        assert(!usb_ctl1_poll() && s_sent == sent);
    }
    fresh_binding();
    s_sample.stream_generation = s_generation;
    s_sample.received = 1;
    s_sample.stamp.age_ms = 41;
    unsigned sent = s_sent;
    assert(!usb_ctl1_poll() && s_sent == sent);
    s_sample.stamp.age_ms = 0;
    assert(!usb_ctl1_poll() && s_sent == sent); /* terminal expiry */
    ++s_sample.received;
    s_now = UINT32_MAX;
    s_writer = ESP_ERR_NOT_FINISHED;
    unsigned attempts = s_attempts;
    const unsigned delays[] = {2, 5, 10};
    for (unsigned i = 0; i < 3; ++i) {
        s_wait_ms = 10;
        assert(!usb_ctl1_poll() && s_attempts == ++attempts && s_wait_ms == delays[i]);
        s_now += delays[i] - 1;
        assert(!usb_ctl1_poll() && s_attempts == attempts);
        ++s_now;
    }
    assert(!usb_ctl1_poll() && s_attempts == ++attempts);
    s_writer = ESP_OK;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_attempts == attempts);
    ++s_sample.received;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    s_writer = ESP_ERR_NOT_FINISHED;
    s_sample.received += 2;
    assert(!usb_ctl1_poll() && s_sent == sent);
    s_writer = ESP_OK;
    ++s_now;
    assert(!usb_ctl1_poll() && s_sent == sent);
    ++s_now;
    assert(!usb_ctl1_poll() && s_sent == ++sent && strstr(s_last, "\"received\":5,"));
    feed("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"skipped\":1,\"expired\":1,\"exhausted\":1"));
    /* A new source may reuse both counters. Never emit the old slot. */
    ++s_source;
    s_sample.received = 7;
    sent = s_sent;
    assert(!usb_ctl1_poll() && s_sent == sent + 1 && strstr(s_last, "\"received\":7,"));
    ++s_sample.series;
    s_sample.received = 9;
    assert(!usb_ctl1_poll() && s_sent == sent + 2 && strstr(s_last, "\"received\":9,"));
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS IMU two samples, age/stall boundaries, bursts, BUSY deadlines and wrap");
}

static void test_imu_schedule(void)
{
    fresh_binding();
    feed("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"streaming\":false") && strstr(s_last, "\"published\":0,"));
    feed("{\"id\":3,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{\"x\":1}}");
    assert(strstr(s_last, "invalid_argument"));
    unsigned sent = s_sent;
    unsigned calls = s_calls;
    s_now = UINT32_MAX - 8;
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH, .epoch = 11},
        .received = UINT32_MAX, .streaming = true, .stream_generation = s_generation,
    };
    request(4, "haptic.effect.play", "{\"effect\":1}");
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    ++s_sample.received;
    s_wait_ms = 10;
    s_now += 17;
    /* No second 20 ms throttle on an independently received sample. */
    assert(!usb_ctl1_poll() && s_sent == ++sent && strstr(s_last, "\"received\":0,"));
    s_result.value = 1;
    /* A same-ID retry must not trigger a second action. Keep the completion reply separate. */
    request(4, "haptic.effect.play", "{\"effect\":1}");
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == ++sent && s_calls == calls + 1);
    expect_tx(4, "haptic.effect.play", "{\"result\":1}");

    request(5, "imu.calibration.read", "{}");
    ++s_sample.received;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == sent);
    s_result.value = 100;
    sv_ctl1_worker_run_one();
    s_updating = true;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    expect_tx(5, "imu.calibration.read", "{\"result\":100}");
    s_updating = false;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    feed("{\"id\":6,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"coalesced\":0") && strstr(s_last, "\"worker_deferred\":1,"));
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS concurrent haptic, IMU control barrier, OTA, clock and counter wrap");
}

static unsigned s_timeline_samples, s_timeline_replies, s_last_received;

static void timeline_frame(void)
{
    /* Send PLAY at the start of each second, accept it at 60 ms, then query
     * its final state 250 ms later. Inspect every frame in the poll so the
     * last IMU event cannot hide an incorrect or missing control reply. */
    unsigned offset = s_now % 1000;
    if (strncmp(s_last, "{\"id\":0,", 8) != 0) {
        bool play = s_timeline_replies % 2 == 0;
        assert(offset == (play ? 60u : 370u));
        expect_tx(3 + s_timeline_replies, play ? "haptic.effect.play" : "haptic.effect.read",
                  play ? "{\"result\":1}" : "{\"result\":16}");
        ++s_timeline_replies;
        return;
    }
    /* Count each distinct sample once. Preserve upstream sequence gaps and wraparound. */
    assert(s_sample.received > s_last_received);
    char prefix[192];
    snprintf(prefix, sizeof(prefix),
             "{\"id\":0,\"target\":\"TX\",\"method\":\"imu.sample.changed\",\"seq\":%u,"
             "\"event\":{\"freshness\":\"fresh\",\"age_ms\":%u,\"sample_sequence\":%u,"
             "\"received\":%u,\"gaps\":%u,",
             s_timeline_samples + 1, (unsigned)s_sample.stamp.age_ms,
             (unsigned)s_sample.axes.sequence, (unsigned)s_sample.received, (unsigned)s_sample.gaps);
    assert(strncmp(s_last, prefix, strlen(prefix)) == 0);
    s_last_received = s_sample.received;
    ++s_timeline_samples;
}

static void timeline_tick(void)
{
    /* Drop one upstream frame per second at 50 Hz and retain its sequence gap. */
    if (s_now % 1000 == 500) {
        ++s_sample.gaps;
        s_sample.stamp.age_ms += 10;
    } else if (s_now % 20 == 0) {
        s_sample.axes.sequence = (uint8_t)(s_now / 20);
        s_sample.stamp.age_ms = 0;
        ++s_sample.received;
    } else {
        s_sample.stamp.age_ms += 10;
    }
    assert(!usb_ctl1_poll());
    s_now += 10;
}

static void test_imu_timeline(void)
{
    s_now = 0;
    fresh_binding();
    s_mode = 9;
    s_simulate = true;
    s_calibration = 104;
    s_imu_state = s_motor_state = 16;
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH}, .streaming = true, .stream_generation = s_generation,
    };
    unsigned id = 3;
    s_timeline = true;
    for (unsigned window = 0; window < 60; ++window) {
        unsigned start = s_timeline_samples;
        for (unsigned second = 0; second < 30; ++second) {
            request(id++, "haptic.effect.play", "{\"effect\":1}");
            sv_ctl1_worker_run_one();
            assert(s_now % 1000 == 60 && s_motor_state == 18);
            for (unsigned ms = 60; ms < 310; ms += 10) {
                timeline_tick();
            }
            s_motor_state = 16;
            request(id++, "haptic.effect.read", "{}");
            sv_ctl1_worker_run_one();
            assert(s_now % 1000 == 370);
            for (unsigned ms = 370; ms < 1000; ms += 10) {
                timeline_tick();
            }
        }
        assert(s_now == (window + 1) * 30000);
        assert(s_sample.received == (window + 1) * 1470 && s_sample.gaps == (window + 1) * 30);
        assert(s_timeline_samples - start >= 1440 && s_timeline_samples - start <= 1470);
        assert(s_timeline_replies == (window + 1) * 60);
    }
    s_timeline = false;
    assert(s_op_count[SV_AC710_AUX_HAPTIC_PLAY] == 1800);
    assert(s_op_count[SV_AC710_AUX_HAPTIC_GET_STATE] == 1800);
    s_sample = (sv_mic_imu_snapshot_t){0};
    exchange(id, "imu.stream.close", "{}", "{\"result\":0}");
    assert(s_imu_state == 16);
    memset(s_op_count, 0, sizeof(s_op_count));
    s_mode = 0;
    s_simulate = false;
    printf("PASS virtual IMU 60 x 30 s: %u/%u samples, 1800 PLAY and 1800 state replies\n",
           s_timeline_samples, (unsigned)(60 * 1470));
}

static void test_streaming_ownership(void)
{
    fresh_binding();
    s_simulate = true;
    s_transport = ESP_OK;
    s_mode = 1;
    request(2, "haptic.effect.play", "{\"effect\":1}");
    ++s_source;
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && !s_op_count[0x31]);
    expect_tx(2, "haptic.effect.play", "unavailable");
    fresh_binding();
    s_calibration = 104;
    s_imu_state = 16;
    unsigned calls = s_calls;
    exchange(2, "imu.sample.read", "{}", "{\"freshness\":\"no_sample\"}");
    assert(s_calls == calls);
    exchange(3, "imu.stream.open", "{}", "{\"result\":1}");
    exchange(4, "imu.stream.open", "{}", "{\"result\":1}");
    assert(s_op_count[0x20] == 1 && s_op_count[0x26] == 1);
    exchange(5, "haptic.effect.play", "{\"effect\":1}", "{\"result\":1}");
    assert(!sv_ctl1_mode_pending());
    s_mode = 0;
    s_pairing = true;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_active() && sv_ctl1_mode_imu_blocked());
    s_pairing = false;
    assert(!usb_ctl1_poll() && sv_ctl1_tx_active());
    sv_ctl1_worker_run_one();
    assert(s_op_count[0x22] == 1 && s_op_count[0x32] == 1 && !sv_ctl1_mode_pending());
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_active());

    /* A stream opened in monitor mode can be borrowed while still warming. */
    exchange(6, "imu.stream.open", "{}", "{\"result\":1}");
    s_mode = 2;
    exchange(7, "imu.stream.open", "{}", "{\"result\":1}");
    s_mode = 0;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_active() && s_imu_state == 17);
    exchange(8, "imu.stream.close", "{}", "{\"result\":0}");
    s_mode = 3;
    s_calibration = 25;
    exchange(9, "imu.stream.open", "{}", "busy");
    assert(s_imu_state == 16);
    s_calibration = 100;
    exchange(10, "imu.stream.open", "{}", "{\"result\":1}");
    s_calibration = 50;
    fresh_binding();
    sv_ctl1_worker_run_one();
    assert(s_imu_state == 17 && sv_ctl1_mode_pending());
    s_now += 501;
    s_calibration = 100;
    assert(!usb_ctl1_poll());
    sv_ctl1_worker_run_one();
    assert(s_imu_state == 16 && !sv_ctl1_mode_pending());

    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    ++s_source;
    assert(!usb_ctl1_poll());
    sv_ctl1_worker_run_one();
    assert(s_imu_state == 17 && sv_ctl1_mode_imu_blocked() && sv_ctl1_mode_failures() == 1);
    s_mode = 0;
    s_simulate = false;
    puts("PASS explicit ownership, borrowed warmup, pairing, CDC cleanup, calibration and source fence");
}

static void test_open_delivery(void)
{
    fresh_binding();
    s_sample = (sv_mic_imu_snapshot_t){0};
    s_result = (sv_mic_v7_reply_t){.value = 1};
    s_writer = ESP_ERR_NOT_FINISHED;
    request(2, "imu.stream.open", "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH}, .received = 1,
        .streaming = true, .stream_generation = s_generation,
    };
    unsigned sent = s_sent, calls = s_calls;
    s_now += 251;
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == sent && sv_ctl1_mode_imu_blocked());
    request(2, "imu.stream.open", "{}");
    expect_tx(2, "imu.stream.open", "{\"result\":1}");
    assert(!usb_ctl1_poll() && s_sent == sent + 1 && s_calls == calls);
    ++s_sample.received;
    assert(!usb_ctl1_poll() && s_sent == sent + 2 && s_calls == calls);
    assert(strstr(s_last, "imu.sample.changed"));
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS dropped OPEN blocks events until the cached ACK reaches CDC");
}

int main(void)
{
    const usb_ctl1_platform_t platform = {
        .board_name = "real_v7_boe_3_97_no_small", .reset_name = reset_name,
        .cdc_connected = yes, .display_ready = yes, .periodic_suppressed = no,
        .streaming_session = display_session,
    };
    assert(usb_ctl1_configure_platform(&platform) == ESP_OK);
    test_methods();
    test_haptic_discovery();
    test_haptic();
    test_errors();
    test_replay_and_deadline();
    test_pending_replay();
    test_generation();
    test_i2s();
    test_battery();
    test_samples();
    test_imu_jitter();
    test_imu_schedule();
    test_open_delivery();
    test_imu_timeline();
    test_streaming_ownership();
}
