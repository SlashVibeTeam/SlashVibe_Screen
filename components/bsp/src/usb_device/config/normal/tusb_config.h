#pragma once

#include "esp_attr.h"
#include "sdkconfig.h"


#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFG_TUSB_MCU
#error CFG_TUSB_MCU must be defined by the ESP-IDF TinyUSB build
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_FREERTOS
#endif

#define CFG_TUSB_OS_INC_PATH freertos/
#define CFG_TUD_ENABLED 1
#define CFG_TUSB_RHPORT1_MODE (OPT_MODE_DEVICE | OPT_MODE_HIGH_SPEED)
#define CFG_TUD_MAX_SPEED OPT_MODE_HIGH_SPEED
#if CONFIG_TINYUSB_MODE_DMA
#define CFG_TUD_DWC2_DMA_ENABLE 1
#if CONFIG_CACHE_L1_CACHE_LINE_SIZE && CONFIG_SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
#define CFG_TUD_MEM_DCACHE_ENABLE 1
#define CFG_TUD_MEM_DCACHE_LINE_SIZE CONFIG_CACHE_L1_CACHE_LINE_SIZE
#define CFG_TUSB_MEM_SECTION \
    __attribute__((aligned(CONFIG_CACHE_L1_CACHE_LINE_SIZE))) DRAM_ATTR
#else
#define CFG_TUD_MEM_DCACHE_ENABLE 0
#define CFG_TUD_MEM_CACHE_ENABLE 0
#define CFG_TUSB_MEM_SECTION __attribute__((aligned(4))) DRAM_ATTR
#endif
#endif

#ifndef CFG_TUD_ENDPOINT0_SIZE
#define CFG_TUD_ENDPOINT0_SIZE 64
#endif

#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG 0
#endif

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

#define CFG_TUD_CDC 1
#define CFG_TUD_CDC_RX_BUFSIZE 1024
#define CFG_TUD_CDC_TX_BUFSIZE 4096
#define CFG_TUD_MSC 0
#define CFG_TUD_MIDI 0
#define CFG_TUD_VENDOR 1
/* One callback per Bulk OUT packet, including full-size packets. */
#define CFG_TUD_VENDOR_TXRX_BUFFERED 0
#define CFG_TUD_VIDEO 0
#define CFG_TUD_HID 0

#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
#include "tusb_config_uac.h"
#else
#define CFG_TUD_AUDIO 0
#endif

#ifdef __cplusplus
}
#endif
