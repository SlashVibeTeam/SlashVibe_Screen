# AC710 cross-end pairing state machine

The [pairing state machine](src/pairing/slashvibe_ac710_pair.c) of `sv_mic` is responsible for pairing transactions, state verification, and timeout settings.
The state machine sends messages through the `slashvibe_ac710_pair_send_t` callback, and this can be tested independently of the device port and FreeRTOS.

The caller provides a non-zero transaction for each transaction, and continues to submit received messages as well as calling `tick`.
The polling interval is 300 ms, and the entire transaction can last up to 30 seconds. Transmission interruptions, expired transactions, or endpoint errors will result in a clear failure.
The callback must copy the payload before returning, and should not re-enter the state machine. All calls are executed serially by the same bounded worker.

The [pairing runtime](src/pairing/slashvibe_ac710_pair_runtime.c) of P4 connects the RX UART to the TX USB.
Manage queues, TX maintain leases, and Screen OTA are mutually exclusive. During operation, it is required to enable the AC710 protocol at both ends of RX and TX, as well as TX USB maintenance.
The pairing completion indicates the completion of this transaction. We cannot rely solely on the cached result to determine that the current 2.4G link is still online.

Use the [hardware verification guide](../../tests/README.md) for connected-device checks.
