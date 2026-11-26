#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "bsp/usb_audio_format.h"

bool usb_audio_runtime_speaker_active(void);
bool usb_audio_runtime_is_streaming(void);
bool usb_audio_runtime_is_active(void);
void usb_audio_runtime_reset(void);
void usb_audio_runtime_suspend(bool suspended);
#ifdef __cplusplus
}
#endif
