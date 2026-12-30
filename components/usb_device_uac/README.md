# USB Audio Class on Screen V6 and V7

Screen uses Espressif `usb_device_uac` 1.3.2 and the locked TinyUSB `0.21.0~1`.
The BSP installs the composite USB device. The audio component owns the
microphone and speaker workers. Register the [P4 audio callbacks](../sv_mic/src/audio/usb_input.c)
before enumeration. [Espressif component](https://github.com/espressif/esp-iot-solution/tree/0a9293ff59/components/usb/usb_device_uac)

## Audio streams

Both directions carry 16-bit mono PCM. The microphone uses 32 kHz. The
speaker defaults to 48 kHz and also supports 44.1 kHz. At high speed,
the speaker OUT interval is 125 microseconds on V6 and 1 ms on V7. Feedback
uses samples per microframe at high speed and samples per millisecond at full
speed. V7 adjusts the microphone FIFO threshold and corrects sustained
speaker clock drift. [UAC2 protocol](../../docs/development/cross_device_protocol.md#uac2)
and [USB descriptors](../bsp/src/usb_device/descriptors.c)

On both boards the microphone Feature Unit declares only a read-write master
mute and no volume. While muted the stream keeps its clock and sends all-zero
PCM. USB attach, detach and boot clear the mute. [Mute handling](usb_device_uac.c)

## Callback changes in 0.3.199

When updating a custom `uac_device_config_t`, use designated initializers.
The microphone close callback takes `(void *ctx, bool resume_live)`. A
live resume discards stale preroll, while a new stream keeps its initial
preroll. The speaker close callback returns `esp_err_t` so the playback
worker can retry a failed release. The optional `set_gain_q15_cb` receives
combined master and channel gain. [Callback declarations](include/usb_device_uac.h)

## Buffers and diagnostics

The microphone frame pool in V6, pointers to the ready and idle queues, the buffer for acquisition and level calculation, the dual-buffer for microphones, the buffer for speaker operation, as well as the IN/OUT software PCM FIFO of TinyUSB, are all linked statically to the PSRAM. The USB isochronous transfer buffer, the feedback word, and the I²S DMA loop are used by the driver through on-chip DMA memory. A placement check for the firmware ELF can be run directly. [PCM acquisition pool](../sv_mic/src/device/slashvibe_mic_control_runtime.c) · [UAC audio mixing workspace](usb_device_uac.c)

The DWC2 DMA patch reports dropped isochronous OUT packets as failed transfers. Empty packets from the microphone endpoint, rejected submissions, and transmission completion results can be read via `SVDBG:HOSTLINK AUDIO_DIAGNOSTICS`. [DWC2 patch](tinyusb_periodic_dma.patch)
