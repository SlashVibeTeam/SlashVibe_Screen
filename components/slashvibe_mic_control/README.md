# The JL RX protocol adaptation for P4

The [RX and TX protocol reference](../../docs/development/cross_device_protocol.md#rx-and-tx) describes the link, framing and channel assignments.

This component includes JL RX control messages, encoding and decoding of AC710 battery status and Hall messages, conversion to PCM format, and UART full-frame transmission algorithms. Common COBS and CRC32C are provided by `slashvibe_wire`.

| Work | The code attribution |
| --- | --- |
| Check RX UART pins, baud rate and I²S inputs | [BSP options](../bsp/Kconfig), [V7 pinout](../../docs/hardware/screen_v7.md) and [native ports](../bsp/include/bsp/mic_rx.h) |
| Handle V7 IMU and haptic transactions | [AUX state machine](sv_ac710_aux.c) and [V7 link](../sv_mic/src/device/v7_link.c) |
| Process JL frames, payloads, or audio sampling formats. | The codec corresponding to this directory |
| Start receiving tasks, manage audio frames, save TX the latest samples | [Microphone device components](../sv_mic/CMakeLists.txt) |
| Read power, Hall, and volume from the application or communication code | [Public API](../sv_mic/include/sv_mic/) |
| Query or maintain pairing transactions. | [Pairing State Machine](../sv_mic/README.md) and [Pairing Runtime](../sv_mic/src/pairing/slashvibe_ac710_pair_runtime.c) |
| Return power and Hall data to Mac through the control message | [Communication Adaptation](../../components/sv_hostlink/src/control/runtime/ctl1_mic.c) |

RX provides control and forwarding of TX data via UART. Pairing, Hall maintenance, and RX OTA reuse of resources on the current port are managed. The TX USB channel for P4 has separate configurations and sessions. The implementation of battery cache and wireless switching is described in [sv_mic](../sv_mic/).
