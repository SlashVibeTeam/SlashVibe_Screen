/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "uac_descriptors.h"

/* Only CPU-accessed PCM payloads live here. USB transaction buffers keep
 * TinyUSB's DMA-capable placement. */
#if defined(ESP_PLATFORM) && CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
#if !CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY
#error "V6 UAC PCM buffers require external BSS"
#endif
#include "esp_attr.h"
#define SV_UAC_PCM_STORAGE EXT_RAM_BSS_ATTR
#else
#define SV_UAC_PCM_STORAGE
#endif

//------------- CLASS -------------//
// The number of audio interfaces
#define CFG_TUD_AUDIO             1

//--------------------------------------------------------------------
// AUDIO CLASS DRIVER CONFIGURATION
//--------------------------------------------------------------------

// Enable feedback EP
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP                             (SPEAK_CHANNEL_NUM > 0)

// Enable/disable conversion from 16.16 to 10.14 format on full-speed devices
#if CONFIG_UAC_SUPPORT_MACOS
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_FORMAT_CORRECTION              1
#endif

#define CFG_TUD_AUDIO_FUNC_1_DESC_LEN                                TUD_AUDIO_DEVICE_DESC_LEN

// How many formats are used, need to adjust USB descriptor if changed
#define CFG_TUD_AUDIO_FUNC_1_N_FORMATS                               1

#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_TX                           MIC_CHANNEL_NUM
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX                           SPEAK_CHANNEL_NUM

// Bit resolution and slot size selected via Kconfig (UAC_BIT_RESOLUTION).
// 16-bit -> 2 bytes/sample, 24-bit and 32-bit -> 4 bytes/sample (24-in-32 / 32-in-32).
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_TX          CONFIG_UAC_BYTES_PER_SAMPLE
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_RESOLUTION_TX                  CONFIG_UAC_BIT_RESOLUTION
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_RX          CONFIG_UAC_BYTES_PER_SAMPLE
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_RESOLUTION_RX                  CONFIG_UAC_BIT_RESOLUTION
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_TX                    (CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_TX * CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_TX)
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX                    (CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_RX * CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX)

// EP and buffer size - for isochronous EP´s, the buffer and EP size are equal (different sizes would not make sense)
#define CFG_TUD_AUDIO_ENABLE_EP_IN                1

// MIC IN EP (device-to-host = TX): keep EP size aligned to one complete audio frame.
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_IN    ((UAC_MIC_SAMPLE_RATE / 1000 + 1) * CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_TX)

// EP-IN FIFO: TinyUSB flow control needs >= 4 packets, and the refill gate
// (waits for MIC_INTERVAL_MS of free space) needs depth > 2*MIC_INTERVAL_MS
// to be able to reach the depth/2 setpoint.
#if (2 * MIC_INTERVAL_MS + 2) > 4
#define UAC_MIC_FIFO_PACKETS  (2 * MIC_INTERVAL_MS + 2)
#else
#define UAC_MIC_FIFO_PACKETS  4
#endif
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ      CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_IN * UAC_MIC_FIFO_PACKETS
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX         CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_IN  // Maximum EP IN size for all AS alternate settings used

// EP and buffer size - for isochronous EP´s, the buffer and EP size are equal (different sizes would not make sense)
#define CFG_TUD_AUDIO_ENABLE_EP_OUT               (SPEAK_CHANNEL_NUM > 0)

// SPK OUT EP (host-to-device = RX): keep EP size aligned to one complete audio frame.
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_OUT   ((UAC_SPK_DEFAULT_RATE / 1000 + 1) * CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX)

/* Keep the playback batch size and feedback operating point independent of FIFO headroom. */
#define UAC_SPK_SERVICE_WINDOW_BYTES (CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_OUT * (SPK_INTERVAL_MS + 1))
#if CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL && CONFIG_USB_DEVICE_UAC_AS_PART && \
    CONFIG_SLASHVIBE_USB_AUDIO_ENABLE && CONFIG_TINYUSB_MODE_DMA && SPEAK_CHANNEL_NUM
/* TinyUSB's native FIFO accepts at most 32 KiB. Its Audio class still requires
 * one packet of software FIFO storage when RX is routed to our wider ring. */
#define UAC_SPK_RING_BYTES                       (100u * 1024u)
#define UAC_SPK_FEEDBACK_LEVEL_MAX               4096u
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ     CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_OUT
#elif CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ     4096
#else
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ     UAC_SPK_SERVICE_WINDOW_BYTES
#endif
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX        CFG_TUD_AUDIO_FUNC_1_FORMAT_1_EP_SZ_OUT // Maximum EP OUT size for all AS alternate settings used

// Number of Standard AS Interface Descriptors (4.9.1) defined per audio function - this is required to be able to remember the current alternate settings of these interfaces - We restrict us here to have a constant number for all audio functions (which means this has to be the maximum number of AS interfaces an audio function has and a second audio function with less AS interfaces just wastes a few bytes)
#define CFG_TUD_AUDIO_FUNC_1_N_AS_INT             (NUM_INTERFACES - 1)

// Size of control request buffer
#define CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ    64

#ifdef __cplusplus
}
#endif
