# V6 used in Espressif USB Device UAC

V6 Use Espressif `usb_device_uac` 1.3.2, in conjunction with the project-locked TinyUSB `0.21.0~1`. [Espressif Component Base](https://github.com/espressif/esp-iot-solution/tree/0a9293ff59/components/usb/usb_device_uac)

Components are used in a composite device manner within Screen. BSP installs TinyUSB, and the UAC component holds the Audio class callback, microphone acquisition tasks, and speaker playback tasks. The P4 adaptation layer registers acquisition and playback interfaces before USB enumeration. PCM is 32 kHz, 16-bit, and mono.

Local adaptation includes the following changes. These should be reviewed item by item when updating the upstream version.

- V6 The two-way configuration separates the speaker OUT, the microphone IN and the visible feedback IN. USB The first feedback for each 125 μs down speaker data is 4 samples per microscope. Full speed USB For each 1 ms feedback, 32 samples. The patches are initialised before the first submission and are coded by the describer as high speed 4 bytes or full speed 3. Maintaining the current feedback status while the switch microphones are in play. [descripts](../bsp/src/usb_device/descriptors.c) [TinyUSB Patch](tinyusb_audio.patch)
- The pure microphone configuration closes the OUT and feedback peer. The FS and HS descriptioners are separated by 1 and 4 and serve every 1 ms.
- In both configurations the microphone Feature Unit declares only a read-write master mute and no volume. While muted the stream keeps its clock and sends all-zero PCM. USB attach, detach and boot clear the mute. [Mute handling](usb_device_uac.c)
- Composite devices can notify of disconnection, suspension, and restoration. The microphone task executes data acquisition and stream termination callbacks in serial order. When there is a change in the stream level, the old PCM frame is returned. After the started data acquisition callback returns, the stream level is checked, and then double buffering is performed.
- When the previous batch of data enters the USB FIFO, it notifies the microphone task of the replenishment. Data retrieval prioritizes waiting for the real I²S frame. If it fails, the task will retry according to the task cycle. When idle, `sv_mic` reserves 160 ms for pre-recording, with two additional 5-millisecond slots for data collection and frame borrowing. If the task creation fails, the activated tasks will be cleared and the initialization markers will be revoked. The next attempt will be successful.

The microphone frame pool in V6, pointers to the ready and idle queues, the buffer for acquisition and level calculation, the dual-buffer for microphones, the buffer for speaker operation, as well as the IN/OUT software PCM FIFO of TinyUSB, are all linked statically to the PSRAM. The USB isochronous transfer buffer, the feedback word, and the I²S DMA loop are used by the driver through on-chip DMA memory. A placement check for the firmware ELF can be run directly. [PCM acquisition pool](../sv_mic/src/device/slashvibe_mic_control_runtime.c) · [UAC audio mixing workspace](usb_device_uac.c)

For V6, the DWC2 Buffer DMA reuses the TinyUSB periodic transmission scheduling. Empty packets from the microphone endpoint, rejected submissions, and transmission completion results can be read via `SVDBG:HOSTLINK AUDIO_DIAGNOSTICS`. [DWC2 patch](tinyusb_periodic_dma.patch)
