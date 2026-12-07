# P4-to-TX USB maintenance

The [RX and TX protocol reference](../../docs/development/cross_device_protocol.md#rx-and-tx) describes the transport and channel assignments.

This component is responsible for the TXUSB protocol codec and maintaining sessions, and relies solely on `slashvibe_wire`.
`slashvibe_aw_uart_v1.*` Keep the existing API names and the still used AW/AC710 protocol branch.
The source code has been transferred from the RX component to this location. The USB driver, POGO power supply gating, and the OTA integration are located in
[BSP's TX USB runtime](../bsp/src/mic_tx_usb/runtime.c) and [HostLink's TX OTA bridging](../sv_hostlink/src/maintenance/endpoints/slashvibe_tx_usb_ota_bridge.c).

TX USB is used for maintenance, OTA updates, pairing, and bounded log reading. Audio and AC710 battery status inquiries continue to be handled via RX.
For a complete list of dependencies between components, see the [RX adaptation notes](../slashvibe_mic_control/README.md).

## Configure and connect

- `SLASHVIBE_TX_USB_AC710_COMPAT` can be independently selected for TX USB protocols, without reusing RX
  `SLASHVIBE_MIC_AC710_COMPAT`. If V6 is set to default, both are explicitly enabled; if TX is disabled, the old AW branch will be used.
- P4 High-speed TinyUSB Device for use with computers; TX Utilizing full-speed Host controller
  `peripheral_map = BIT1`, the internal PHY is GPIO26 D- / GPIO27 D+.
- Enable TX maintenance requires `SLASHVIBE_TX_USB_MAINTENANCE_ENABLE` and
  `SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED`. Kconfig is disabled by default. Currently, V6 is set to defaults.
  According to the confirmed wiring configuration, the entry is set to `sdkconfig.defaults`.
  The old `usb_connect_tx` overlay configuration has been removed as it is no longer supported.
- POGO 5 V power supply and charging are independent of USB sessions. Enumeration, heartbeat timeout, and reconnection do not affect VBUS.
  Activity or locked power failures will terminate the maintenance session.

After the host turns on TX CDC (VID:PID `3654:4655`) and sets DTR/RTS, a valid PING is required twice.
The response indicates readiness to proceed. When no devices are found, bounded backoff retries are performed at 250, 500, 1000, and 2000 ms.
After a physical disconnection, it is reconnected with CDC. If the heartbeat timeout occurs, the handle of CDC is retained and a rehandshake is performed, without triggering a power loss or re-enumeration.

## Diagnostics and OTA

Maintain the status through `SVDBG:TXUSB STATUS`, `TEST`, `PING`, and `QUERY`.
`QUERY` queries the OTA status, not the battery level. `PASS_ENUM` only demonstrates USB standard enumeration.
`PASS_CDC` Further proof of interface matching; `PASS_PROTOCOL` only after two PING handshake procedures.
Devices in ROM/download mode may be checked through enumeration, but this does not indicate that the application maintenance protocol is enabled.

The upgrade from computer to TX reuses the P4 `SVBIN` CDC channel. DATA uses a wait-for-confirmation method, with a maximum of 192 bytes per piece.
Only P4 is confirmed after the TX expected return level `next_offset`. For upgraded use, `creator_tools/device/send_tx_usb_ota.py` is required.
The `db_update_data.bin` and `sv-tx-usb-ota-v1` manifests of JL.
For steps on packaging, sending, and version verification after restart, see
[TX USB OTA Instructions](../../docs/development/ota.md#tx-usb-ota).

The TX session uses the shared codecs and can build independently of RX headers and objects. Check TX and RX upgrade behavior on the target hardware. [Firmware update guide](../../docs/development/ota.md)

## TX Software Transport Mode

Screen`0.3.141` Add the following entry, using the existing unique CDC reader and TXUSB worker;
Both `main` and `DIY_Mode` contain this compatibility capability. Each branch still needs to be built and verified separately:

```text
SVDBG:TXUSB SHIP_QUERY
SVDBG:TXUSB SHIP_ARM
SVDBG:TXUSB SHIP_CANCEL
SVDBG:TXUSB SHIP_STATUS
```

Use `SVDBG:TXUSB STATUS` to identify `READY usb_now=1 enum=1 protocol=1`.
`SHIP_QUERY/ARM/CANCEL` returns to `queued=1` only to indicate acceptance, followed by asynchronous output
`SVDBG:TXUSB SHIP`; `SHIP_STATUS` passively reads the result of this request, without re-sending it.
The output `op` represents QUERY=0, ARM=1, CANCEL=2; `state` represents NORMAL=0, ARMED=1, LOCKED=2.
`result` follows TX: 0=OK, 1=INVALID, 2=BUSY, 3=NO_POWER, 4=STORAGE.
`outcome` represents 0=IDLE, 1=QUEUED, 2=WAITING, 3=CONFIRMED, 4=TIMEOUT.
5=DISCONNECTED, 6=SEND_FAILED; when there are no device results, `state/result=255`.

Only `confirmed=1 outcome=3 state=1 result=0` indicates that the ARM has been saved. At this point,
`action=REMOVE_FROM_CHARGER`. It continues to operate even when the power supply is removed; manually removed by TX
Ensure the power is completely disconnected and the device is locked. Place it back in the power-charging case for about 1 second, then it will be unlocked by TX.
This is the software transportation function of TX. The final shutdown, wake-up, shielding, and transportation of current require actual testing. The ARM response itself does not prove these results.

Each request can last up to 2500 ms in the queue, and the response can wait up to 1500 ms after sending. No automatic retransmission is provided.
Cuts, downtime, power failures, or heartbeat failures will render old results invalid, and late responses will not be considered as confirmation of new requests.
If there is a timeout or a USB write failure, `guarded=1` will be retained. First, perform a QUERY check; ARM cannot be resent blindly.
Prevent new TX, OTA, RX, OTA and wired pairing when ARMED, device rejection or result is unknown;
After the confirmation of QUERY/CANCEL is NORMAL, the access control during this period is lifted. Memory records from P4 restart do not constitute evidence of the TX state.
USB Reconnection does not switch POGO power supply.

Only existing compatible implementations of TX are adapted here. No new cross-terminal protocols or product qualifications are established.
Transport service semantics and existing channel 6 bytes remain unchanged.
The Screen-side implementation uses the existing TX transport and shipping behavior.

Verify state transitions, timeouts, invalidation, heartbeats, and maintenance exclusivity on the target device. [Hardware verification](../../tests/README.md)
