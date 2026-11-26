#pragma once

#include <stddef.h>
#include <stdint.h>
#include "tusb.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    ITF_NUM_CDC = 0,
    ITF_NUM_CDC_DATA,
#if CFG_TUD_AUDIO
    ITF_NUM_AUDIO_CONTROL,
#if CONFIG_UAC_SPEAKER_CHANNEL_NUM
    ITF_NUM_AUDIO_SPEAKER,
#endif
    ITF_NUM_AUDIO_STREAMING,
#endif
#if CFG_TUD_VENDOR
    ITF_NUM_STREAMING,
#endif
    ITF_NUM_TOTAL,
};

enum {
    EPNUM_CDC_NOTIF = 0x81,
#if CFG_TUD_AUDIO
    EPNUM_CDC_OUT = 0x01,
#else
    EPNUM_CDC_OUT = 0x02,
#endif
    EPNUM_CDC_IN = 0x82,
#if CFG_TUD_VENDOR
    EPNUM_STREAMING_OUT = 0x04,
#endif
#if CFG_TUD_AUDIO
#if CONFIG_UAC_SPEAKER_CHANNEL_NUM
    EPNUM_AUDIO_OUT = 0x03,
    EPNUM_AUDIO_IN = 0x84,
    EPNUM_AUDIO_FEEDBACK = 0x85,
#else
    EPNUM_AUDIO_IN = 0x83,
#endif
#endif
};

extern const tusb_desc_device_t usb_desc_device;
extern const uint8_t usb_fs_configuration_descriptor[];

#if (TUD_OPT_HIGH_SPEED)
extern const uint8_t usb_hs_configuration_descriptor[];
extern const tusb_desc_device_qualifier_t usb_device_qualifier;
#endif

extern const char *usb_string_descriptor[];
extern const size_t usb_string_descriptor_count;
enum { BSP_USB_SERIAL_STRING_INDEX = 3 };

#ifdef __cplusplus
}
#endif
