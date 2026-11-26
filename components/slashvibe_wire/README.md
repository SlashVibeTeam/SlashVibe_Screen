# Shared Encoding Original

This component only provides `slashvibe_wire_crc32c`, `slashvibe_wire_cobs_encode`, and
`slashvibe_wire_cobs_decode` is used jointly by RX, UART, and TX, USB codec.
Extract from existing codecs to avoid maintaining the same verification or encoding algorithm twice.

The component does not rely on ESP-IDF drivers, FreeRTOS, LVGL, RX, or TX services.
COBS's input and output do not contain the `0x00` delimiter at the end of the transport layer; the buffer is provided by the caller.
Return `false` if the capacity is insufficient or the input is invalid. The caller will only use the output and its length if it is successful.
Channel, message length, serial number, and chip compatibility rules are still checked by their respective codecs.

See the [RX codec](../slashvibe_mic_control/) and [TX codec](../slashvibe_tx_usb_maintenance/) for current callers.
