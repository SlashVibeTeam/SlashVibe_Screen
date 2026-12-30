/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef esp_err_t (*uac_output_cb_t)(uint8_t *buf, size_t len, void *cb_ctx);
typedef esp_err_t (*uac_input_cb_t)(uint8_t *buf, size_t len, size_t *bytes_read, void *cb_ctx);
typedef void (*uac_set_mute_cb_t)(uint32_t mute, void *cb_ctx);
typedef void (*uac_set_volume_cb_t)(uint32_t volume, void *cb_ctx);

/**
 * @brief USB UAC Device Config
 *
 */
typedef struct  {
    bool skip_tinyusb_init;                      /*!< if true, the Tinyusb and usb phy will not be initialized */
    uac_output_cb_t output_cb;                   /*!< P4: ESP_ERR_NOT_ALLOWED requests route release */
    uac_input_cb_t input_cb;                     /*!< callback function for UAC data input, if NULL, input will be disabled */
    uac_set_mute_cb_t set_mute_cb;               /*!< callback function for set mute, if NULL, the set mute request will be ignored */
    uac_set_volume_cb_t set_volume_cb;           /*!< callback function for set volume, if NULL, the set volume request will be ignored */
    /* Called by the mic worker. Resume a suspended Alt 1 without replaying preroll. */
    esp_err_t (*mic_close_cb)(void *ctx, bool resume_live);
    /* Mic worker only, after reading PCM. No waits or ownership changes. */
    size_t (*mic_buffered_samples)(void);
    esp_err_t (*spk_close_cb)(void *ctx);        /*!< Speaker worker retries a failed nonblocking release */
    void (*set_gain_q15_cb)(uint16_t gain, void *ctx); /*!< Mono master × channel gain, 32768 is unity */
    void *cb_ctx;                                /*!< callback context, for user specific usage */
#if CONFIG_USB_DEVICE_UAC_AS_PART
    int spk_itf_num;                             /*!< If CONFIG_USB_DEVICE_UAC_AS_PART is enabled, you need to provide the speaker interface number */
    int mic_itf_num;                             /*!< If CONFIG_USB_DEVICE_UAC_AS_PART is enabled, you need to provide the mic interface number */
#endif
} uac_device_config_t;

typedef struct {
    uint32_t queued_empty;
    uint32_t rejected;
    uint32_t complete_empty;
    uint32_t failed;
    uint32_t data_packets;
    uint32_t short_reads;
} uac_mic_transfer_stats_t;

typedef struct {
    uint32_t failed;
    uint32_t empty;
    uint32_t rearm_failed;
    uint32_t overwritten_frames;
    uint32_t expanded, compressed;
} uac_spk_transfer_stats_t;

/* Nonblocking, boot-wide counters. Reads never clear the ISR's statistics. */
uac_spk_transfer_stats_t uac_device_spk_transfer_stats(void);
uac_mic_transfer_stats_t uac_device_mic_transfer_stats(void);
void uac_device_mic_reset(void);
void uac_device_mic_suspend(bool suspended);
/* SV Mic master mute (UAC2 Feature Unit, set by the host through CoreAudio).
 * While muted the stream keeps running and carries all-zero PCM. */
void uac_device_mic_set_mute(bool muted);
bool uac_device_mic_muted(void);
bool uac_device_mic_active(void);
void uac_device_spk_reset(void);
void uac_device_spk_suspend(bool suspended);
bool uac_device_spk_active(void);
/* Only for the playback worker inside output_cb. */
bool uac_device_spk_batch_current(void);
/* Rate of the current playback batch, or zero if its USB session has ended. */
uint32_t uac_device_spk_batch_sample_rate(void);
uint32_t uac_device_spk_usb_bytes(void);
uint32_t uac_device_spk_fifo_need_peak(void);
void uac_device_spk_feedback_stats(uint32_t *packets, uint32_t *value);

/* Called once by the USB owner before enumeration. A failed start can be retried. */
esp_err_t uac_device_init(uac_device_config_t *config);

#ifdef __cplusplus
}
#endif
