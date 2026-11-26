/*
 * SPDX-FileCopyrightText: 2023-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <string.h>
#include <stdatomic.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_private/usb_phy.h"
#include "esp_timer.h"
#include "tusb.h"
#include "uac_config.h"
#include "usb_device_uac.h"
#include "uac_descriptors.h"
#include "uac_speaker_period.h"

static const char *TAG = "usbd_uac";

/* Completion and steady-state submission are observed on the USB IRQ path.
 * The startup ZLP completes here, but is queued by SET_INTERFACE separately. */
static atomic_uint mic_queued_empty;
static atomic_uint mic_rejected;
static atomic_uint mic_complete_empty;
static atomic_uint mic_failed;
static atomic_uint mic_data_packets;

void sv_uac_mic_note_submit(bool accepted)
{
    atomic_fetch_add_explicit(accepted ? &mic_queued_empty : &mic_rejected, 1, memory_order_relaxed);
}

void sv_uac_mic_note_complete(bool success, uint32_t bytes)
{
    atomic_uint *counter = &mic_failed;
    if (success) counter = bytes ? &mic_data_packets : &mic_complete_empty;
    atomic_fetch_add_explicit(counter, 1, memory_order_relaxed);
}

uac_mic_transfer_stats_t uac_device_mic_transfer_stats(void)
{
    return (uac_mic_transfer_stats_t) {
        .queued_empty = atomic_load_explicit(&mic_queued_empty, memory_order_relaxed),
        .rejected = atomic_load_explicit(&mic_rejected, memory_order_relaxed),
        .complete_empty = atomic_load_explicit(&mic_complete_empty, memory_order_relaxed),
        .failed = atomic_load_explicit(&mic_failed, memory_order_relaxed),
        .data_packets = atomic_load_explicit(&mic_data_packets, memory_order_relaxed),
    };
}

static atomic_uint speaker_usb_bytes;

#if CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL && SPEAK_CHANNEL_NUM
#include "bsp/speaker_playback.h"
enum { SPK_PERIOD_FRAMES = SV_SPEAKER_DMA_FRAMES, SPK_PERIOD_BYTES = SPK_PERIOD_FRAMES * CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX };
_Static_assert(SPK_PERIOD_BYTES <= UAC_SPK_SERVICE_WINDOW_BYTES, "playback period must fit the PCM staging block");
_Static_assert(SPK_PERIOD_BYTES <= CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ, "playback period must fit the USB FIFO");
static atomic_uint spk_last_packet_tick;
static atomic_bool spk_wake_queued;
#endif
static atomic_uint speaker_fifo_need_peak;

/* Single producer. A concurrent reader can only lower the space needed between
 * this observation and the write. A peak within capacity rules out overwrites. */
void sv_uac_spk_fifo_note_write(uint16_t needed)
{
    if (needed > atomic_load_explicit(&speaker_fifo_need_peak, memory_order_relaxed))
        atomic_store_explicit(&speaker_fifo_need_peak, needed, memory_order_relaxed);
}

uint32_t uac_device_spk_fifo_need_peak(void)
{
    return atomic_load_explicit(&speaker_fifo_need_peak, memory_order_relaxed);
}

uint32_t uac_device_spk_usb_bytes(void)
{
    return atomic_load_explicit(&speaker_usb_bytes, memory_order_relaxed);
}

static atomic_uint speaker_feedback_packets;
static atomic_uint speaker_feedback_value;

/* Called by the linked TinyUSB Audio class when a UAC2 feedback packet completes. */
void sv_uac_usb_feedback_sent(uint32_t value)
{
    atomic_store_explicit(&speaker_feedback_value, value, memory_order_relaxed);
    atomic_fetch_add_explicit(&speaker_feedback_packets, 1, memory_order_relaxed);
}

void uac_device_spk_feedback_stats(uint32_t *packets, uint32_t *value)
{
    *packets = atomic_load_explicit(&speaker_feedback_packets, memory_order_relaxed);
    *value = atomic_load_explicit(&speaker_feedback_value, memory_order_relaxed);
}

const uint32_t sample_rates[] = {DEFAULT_SAMPLE_RATE};

#define N_SAMPLE_RATES  TU_ARRAY_SIZE(sample_rates)

enum {
    VOLUME_CTRL_0_DB = 0,
    VOLUME_CTRL_10_DB = 2560,
    VOLUME_CTRL_20_DB = 5120,
    VOLUME_CTRL_30_DB = 7680,
    VOLUME_CTRL_40_DB = 10240,
    VOLUME_CTRL_50_DB = 12800,
    VOLUME_CTRL_60_DB = 15360,
    VOLUME_CTRL_70_DB = 17920,
    VOLUME_CTRL_80_DB = 20480,
    VOLUME_CTRL_90_DB = 23040,
    VOLUME_CTRL_100_DB = 25600,
    VOLUME_CTRL_SILENCE = 0x8000,
};

// Resolution per format
const uint8_t spk_resolutions_per_format[CFG_TUD_AUDIO_FUNC_1_N_FORMATS] = {CFG_TUD_AUDIO_FUNC_1_FORMAT_1_RESOLUTION_RX};
const uint8_t mic_resolutions_per_format[CFG_TUD_AUDIO_FUNC_1_N_FORMATS] = {CFG_TUD_AUDIO_FUNC_1_FORMAT_1_RESOLUTION_TX};

typedef struct {
    usb_phy_handle_t phy_hdl;
    uac_device_config_t user_cfg;
    int8_t mute[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1];         // SPK feature unit (RX = OUT = SPK), +1 for master channel 0
    int16_t volume[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1];      // SPK feature unit (RX = OUT = SPK), +1 for master channel 0
    uint8_t *mic_buf_write;                                      // Pointer to the buffer to write to
    uint8_t *mic_buf_read;                                       // Pointer to the buffer to read from
    int mic_data_size;
    int spk_itf_num;
    int mic_itf_num;
    uint8_t mic_resolution;
    uint32_t current_sample_rate;                                // Current resolution, update on format change
    TaskHandle_t mic_task_handle;
    TaskHandle_t spk_task_handle;
    size_t mic_bytes_per_ms;
    bool spk_active;
    bool spk_suspended;
    unsigned spk_generation;
    unsigned output_generation; /* Last batch dispatched by the sole playback worker. */
    uint32_t mic_generation;
    bool mic_active;
    bool mic_suspended;
} uac_device_t;

#if MIC_CHANNEL_NUM
static SV_UAC_PCM_STORAGE uint8_t s_uac_mic_pcm[2][CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ];
#endif
#if SPEAK_CHANNEL_NUM
static SV_UAC_PCM_STORAGE uint32_t s_uac_spk_pcm[(UAC_SPK_SERVICE_WINDOW_BYTES + 3) / sizeof(uint32_t)];
#endif
static uac_device_t s_uac_state;
static uac_device_t *s_uac_device;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
#define UAC_ENTER_CRITICAL()    portENTER_CRITICAL(&s_mux)
#define UAC_EXIT_CRITICAL()     portEXIT_CRITICAL(&s_mux)

/* Composite device lifecycle is owned by the BSP. The mic task owns the
 * source callback, including release of a partially consumed PCM frame. */
void uac_device_mic_reset(void)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    s_uac_device->mic_data_size = 0;
    s_uac_device->mic_active = false;
    s_uac_device->mic_suspended = false;
    ++s_uac_device->mic_generation;
    UAC_EXIT_CRITICAL();
    if (s_uac_device->mic_task_handle) xTaskNotifyGive(s_uac_device->mic_task_handle);
}

void uac_device_mic_suspend(bool suspended)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    s_uac_device->mic_suspended = suspended;
    s_uac_device->mic_data_size = 0;
    ++s_uac_device->mic_generation;
    UAC_EXIT_CRITICAL();
    if (s_uac_device->mic_task_handle) xTaskNotifyGive(s_uac_device->mic_task_handle);
}

bool uac_device_mic_active(void)
{
    UAC_ENTER_CRITICAL();
    bool active = s_uac_device && s_uac_device->mic_active && !s_uac_device->mic_suspended;
    UAC_EXIT_CRITICAL();
    return active;
}

void uac_device_spk_reset(void)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    s_uac_device->spk_active = false;
    s_uac_device->spk_suspended = false;
    ++s_uac_device->spk_generation;
    UAC_EXIT_CRITICAL();
    if (s_uac_device->spk_task_handle) xTaskNotifyGive(s_uac_device->spk_task_handle);
}

void uac_device_spk_suspend(bool suspended)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    s_uac_device->spk_suspended = suspended;
    ++s_uac_device->spk_generation;
    UAC_EXIT_CRITICAL();
    if (s_uac_device->spk_task_handle) xTaskNotifyGive(s_uac_device->spk_task_handle);
}

bool uac_device_spk_batch_current(void)
{
    UAC_ENTER_CRITICAL();
    const bool valid = s_uac_device && s_uac_device->spk_active && !s_uac_device->spk_suspended &&
                       s_uac_device->spk_generation == s_uac_device->output_generation;
    UAC_EXIT_CRITICAL();
    return valid;
}

bool uac_device_spk_active(void)
{
    UAC_ENTER_CRITICAL();
    bool active = s_uac_device && s_uac_device->spk_active && !s_uac_device->spk_suspended;
    UAC_EXIT_CRITICAL();
    return active;
}

static esp_err_t usb_phy_init(void)
{
    // Configure USB PHY
    usb_phy_config_t phy_conf = {
        .controller = USB_PHY_CTRL_OTG,
        .otg_mode = USB_OTG_MODE_DEVICE,
        .target = USB_PHY_TARGET_INT,
#if CONFIG_TINYUSB_RHPORT_HS
        .otg_speed = USB_PHY_SPEED_HIGH,
#endif
    };
    return usb_new_phy(&phy_conf, &s_uac_device->phy_hdl);
}

static void tusb_device_task(void *arg)
{
    while (1) {
        tud_task();
    }
}

#if !CONFIG_USB_DEVICE_UAC_AS_PART
// Invoked when device is mounted
void tud_mount_cb(void)
{
    s_uac_device->spk_active = false;
    s_uac_device->mic_active = false;
    ESP_LOGI(TAG, "USB mounted");
}

// Invoked when device is unmounted
void tud_umount_cb(void)
{
    ESP_LOGI(TAG, "USB unmounted");
}

// Invoked when usb bus is suspended
// remote_wakeup_en : if host allow us to perform remote wakeup
// Within 7ms, device must draw an average of current less than 2.5 mA from bus
void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    s_uac_device->spk_active = false;
    s_uac_device->mic_active = false;
    ESP_LOGI(TAG, "USB suspended");
}

// Invoked when usb bus is resumed
void tud_resume_cb(void)
{
    ESP_LOGI(TAG, "USB resumed");
}
#endif

// Helper for clock get requests
static bool tud_audio_clock_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    TU_ASSERT(request->bEntityID == UAC2_ENTITY_CLOCK);

    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            TU_LOG1("Clock get current freq %lu\r\n", s_uac_device->current_sample_rate);
            audio_control_cur_4_t curf = { (int32_t) tu_htole32(s_uac_device->current_sample_rate) };
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &curf, sizeof(curf));
        } else if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_4_n_t(N_SAMPLE_RATES) rangef = {
                .wNumSubRanges = tu_htole16(N_SAMPLE_RATES)
            };
            TU_LOG1("Clock get %d freq ranges\r\n", N_SAMPLE_RATES);
            for (uint8_t i = 0; i < N_SAMPLE_RATES; i++) {
                rangef.subrange[i].bMin = (int32_t) sample_rates[i];
                rangef.subrange[i].bMax = (int32_t) sample_rates[i];
                rangef.subrange[i].bRes = 0;
                TU_LOG1("Range %d (%d, %d, %d)\r\n", i, (int)rangef.subrange[i].bMin, (int)rangef.subrange[i].bMax, (int)rangef.subrange[i].bRes);
            }

            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &rangef, sizeof(rangef));
        }
    } else if (request->bControlSelector == AUDIO_CS_CTRL_CLK_VALID && request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t cur_valid = {
            .bCur = 1
        };
        TU_LOG1("Clock get is valid %u\r\n", cur_valid.bCur);
        return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &cur_valid, sizeof(cur_valid));
    }

    TU_LOG1("Clock get request not supported, entity = %u, selector = %u, request = %u\r\n", request->bEntityID, request->bControlSelector, request->bRequest);
    return false;
}

// Helper for clock set requests
static bool tud_audio_clock_set_request(uint8_t rhport, audio_control_request_t const *request, uint8_t const *buf)
{
    (void)rhport;

    TU_ASSERT(request->bEntityID == UAC2_ENTITY_CLOCK);
    TU_VERIFY(request->bRequest == AUDIO_CS_REQ_CUR);

    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_4_t));

        uint32_t target_sample_rate = (uint32_t)((audio_control_cur_4_t const *)buf)->bCur;
        TU_LOG1("Clock set current freq: %ld\r\n", target_sample_rate);

        if (target_sample_rate != s_uac_device->current_sample_rate) {
            // For now, we only support one sample rate
            return false;
        }

        return true;
    } else {
        TU_LOG1("Clock set request not supported, entity = %u, selector = %u, request = %u\r\n",
                request->bEntityID, request->bControlSelector, request->bRequest);
        return false;
    }
}

#if SPEAK_CHANNEL_NUM
void tud_audio_feedback_params_cb(uint8_t func_id, uint8_t alt_itf, audio_feedback_params_t* feedback_param)
{
    (void)alt_itf;
    // Set feedback method to fifo counting
    feedback_param->method = AUDIO_FEEDBACK_METHOD_FIFO_COUNT;
    feedback_param->fifo_count.fifo_threshold = UAC_SPK_SERVICE_WINDOW_BYTES / 2;
    feedback_param->sample_freq = s_uac_device->current_sample_rate;

    /* Feedback can be polled before the host sends its first PCM packet. */
    const unsigned frames_per_second = tud_speed_get() == TUSB_SPEED_HIGH ? 8000 : 1000;
    (void)tud_audio_n_fb_set(func_id,
        (uint32_t)(((uint64_t)feedback_param->sample_freq << 16) / frames_per_second));

    ESP_LOGD(TAG, "Feedback method: %d, sample freq: %"PRIu32"", feedback_param->method, feedback_param->sample_freq);
}

#endif

// Helper for feature unit get requests
static bool tud_audio_feature_unit_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    TU_ASSERT(request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT);
    TU_VERIFY(SPEAK_CHANNEL_NUM && request->bChannelNumber <= SPEAK_CHANNEL_NUM);

    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE && request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t mute1 = {
            .bCur = s_uac_device->mute[request->bChannelNumber]
        };
        TU_LOG1("Get channel %u mute %d\r\n", request->bChannelNumber, mute1.bCur);
        return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &mute1, sizeof(mute1));
    } else if (UAC2_ENTITY_SPK_FEATURE_UNIT && request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_2_n_t(1) range_vol = {
                .wNumSubRanges = tu_htole16(1),
                .subrange[0] = { .bMin = tu_htole16(-VOLUME_CTRL_50_DB), tu_htole16(VOLUME_CTRL_0_DB), tu_htole16(256) }
            };
            TU_LOG1("Get channel %u volume range (%d, %d, %u) dB\r\n", request->bChannelNumber,
                    range_vol.subrange[0].bMin / 256, range_vol.subrange[0].bMax / 256, range_vol.subrange[0].bRes / 256);
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &range_vol, sizeof(range_vol));
        } else if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_2_t cur_vol = {
                .bCur = tu_htole16(s_uac_device->volume[request->bChannelNumber])
            };
            TU_LOG1("Get channel %u volume %d dB\r\n", request->bChannelNumber, cur_vol.bCur / 256);
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &cur_vol, sizeof(cur_vol));
        }
    }
    TU_LOG1("Feature unit get request not supported, entity = %u, selector = %u, request = %u\r\n",
            request->bEntityID, request->bControlSelector, request->bRequest);

    return false;
}

static bool tud_audio_feature_unit_set_request(uint8_t rhport, audio_control_request_t const *request, uint8_t const *buf)
{
    (void)rhport;

    TU_ASSERT(request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT);
    TU_VERIFY(SPEAK_CHANNEL_NUM && request->bChannelNumber <= SPEAK_CHANNEL_NUM);
    TU_VERIFY(request->bRequest == AUDIO_CS_REQ_CUR);

    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_1_t));
        s_uac_device->mute[request->bChannelNumber] = ((audio_control_cur_1_t const *)buf)->bCur;
        TU_LOG1("Set speaker channel %d Mute: %d\r\n", request->bChannelNumber, s_uac_device->mute[request->bChannelNumber]);
        if (s_uac_device->user_cfg.set_mute_cb) {
            s_uac_device->user_cfg.set_mute_cb(s_uac_device->mute[request->bChannelNumber], s_uac_device->user_cfg.cb_ctx);
        }

        return true;
    } else if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_2_t));
        s_uac_device->volume[request->bChannelNumber] = ((audio_control_cur_2_t const *)buf)->bCur;
        int volume_db = s_uac_device->volume[request->bChannelNumber] / 256; // Convert to dB
        int volume = (volume_db + 50) * 2; // Map to range 0 to 100
        TU_LOG1("Set speaker channel %d volume: %d dB (%d)\r\n", request->bChannelNumber, volume_db, volume);
        if (s_uac_device->user_cfg.set_volume_cb) {
            s_uac_device->user_cfg.set_volume_cb(volume, s_uac_device->user_cfg.cb_ctx);
        }
        return true;
    } else {
        TU_LOG1("Feature unit set request not supported, entity = %u, selector = %u, request = %u\r\n",
                request->bEntityID, request->bControlSelector, request->bRequest);
        return false;
    }
}

//--------------------------------------------------------------------+
// Application Callback API Implementations
//--------------------------------------------------------------------+

// Invoked when audio class specific get request received for an entity
bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;

    if (request->bEntityID == UAC2_ENTITY_CLOCK) {
        return tud_audio_clock_get_request(rhport, request);
    }
    if (request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT) {
        return tud_audio_feature_unit_get_request(rhport, request);
    } else {
        TU_LOG1("Get request not handled, entity = %d, selector = %d, request = %d\r\n",
                request->bEntityID, request->bControlSelector, request->bRequest);
    }
    return false;
}

// Invoked when audio class specific set request received for an entity
bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request, uint8_t *buf)
{
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;

    if (request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT) {
        return tud_audio_feature_unit_set_request(rhport, request, buf);
    }
    if (request->bEntityID == UAC2_ENTITY_CLOCK) {
        return tud_audio_clock_set_request(rhport, request, buf);
    }
    TU_LOG1("Set request not handled, entity = %d, selector = %d, request = %d\r\n",
            request->bEntityID, request->bControlSelector, request->bRequest);

    return false;
}

bool tud_audio_set_itf_close_EP_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;

    uint8_t const itf = tu_u16_low(tu_le16toh(p_request->wIndex));
    uint8_t const alt = tu_u16_low(tu_le16toh(p_request->wValue));

#if SPEAK_CHANNEL_NUM
    if (s_uac_device->spk_itf_num == itf && alt == 0) {
        TU_LOG2("Speaker interface closed");
        uac_device_spk_reset();
    }
#endif

#if MIC_CHANNEL_NUM
    if (s_uac_device->mic_itf_num == itf && alt == 0) {
        TU_LOG2("Microphone interface closed");
        uac_device_mic_reset();
    }
#endif

    return true;
}

bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    uint8_t const itf = tu_u16_low(tu_le16toh(p_request->wIndex));
    uint8_t const alt = tu_u16_low(tu_le16toh(p_request->wValue));

    TU_LOG2("Set interface %d alt %d\r\n", itf, alt);

#if SPEAK_CHANNEL_NUM
    if (s_uac_device->spk_itf_num == itf && alt == 1) {
        UAC_ENTER_CRITICAL();
        s_uac_device->spk_active = true;
        ++s_uac_device->spk_generation;
        UAC_EXIT_CRITICAL();
        xTaskNotifyGive(s_uac_device->spk_task_handle);
    }
#endif

#if MIC_CHANNEL_NUM
    if (s_uac_device->mic_itf_num == itf && alt == 1) {
        UAC_ENTER_CRITICAL();
        s_uac_device->mic_data_size = 0;
        ++s_uac_device->mic_generation;
        s_uac_device->mic_resolution = mic_resolutions_per_format[alt - 1];
        s_uac_device->mic_active = true;
        s_uac_device->mic_bytes_per_ms = s_uac_device->current_sample_rate / 1000 * MIC_CHANNEL_NUM * CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_TX;
        UAC_EXIT_CRITICAL();
        // Prefill to the flow-control setpoint (depth/2): the controller only
        // corrects ~0.4% per packet, so from an empty FIFO it climbs for
        // seconds, sending audible zero-length packets on the way. Mirrors
        // the speaker path's buffered start.
        tu_fifo_t *in_ff = tud_audio_get_ep_in_ff();
        if (in_ff != NULL) {
            static const uint8_t zeros[64] = {0};
            uint16_t want = tu_fifo_depth(in_ff) / 2;
            while (want > 0) {
                uint16_t chunk = (want > sizeof(zeros)) ? (uint16_t)sizeof(zeros) : want;
                if (tud_audio_write(zeros, chunk) != chunk) {
                    break;
                }
                want -= chunk;
            }
        }
        xTaskNotifyGive(s_uac_device->mic_task_handle);
        TU_LOG1("Microphone interface %d-%d opened", itf, alt);
        printf("Microphone interface %d-%d opened\n", itf, alt);
    }
#endif

    return true;
}

#if SPEAK_CHANNEL_NUM
bool tud_audio_rx_done_isr(uint8_t rhport, uint16_t n_bytes_received, uint8_t func_id, uint8_t ep_out, uint8_t cur_alt_setting)
{
    (void)rhport;
    atomic_fetch_add_explicit(&speaker_usb_bytes, n_bytes_received, memory_order_relaxed);
    (void)func_id;
    (void)ep_out;
    (void)cur_alt_setting;
#if CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL
    if (!n_bytes_received) return true;
    atomic_store_explicit(&spk_last_packet_tick, xTaskGetTickCountFromISR(), memory_order_relaxed);
    if (tud_audio_n_available(func_id) < SPK_PERIOD_BYTES ||
        atomic_exchange_explicit(&spk_wake_queued, true, memory_order_relaxed)) return true;
#endif
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(s_uac_device->spk_task_handle, &wake);
    if (wake) portYIELD_FROM_ISR();
    return true;
}

#endif

bool tud_audio_tx_done_isr(uint8_t rhport, uint16_t n_bytes_sent, uint8_t func_id, uint8_t ep_in, uint8_t cur_alt_setting)
{
    (void)rhport;
    (void)n_bytes_sent;
    (void)ep_in;
    (void)cur_alt_setting;
    size_t bytes_require = MIC_INTERVAL_MS * s_uac_device->mic_bytes_per_ms;

    tu_fifo_t *sw_in_fifo = tud_audio_n_get_ep_in_ff(func_id);
    uint16_t fifo_remained = tu_fifo_remaining(sw_in_fifo);
    if (fifo_remained < bytes_require) {
        return true;
    }

    bool consumed = false;
    UAC_ENTER_CRITICAL();
    if (s_uac_device->mic_data_size > 0) {
        tud_audio_n_write(func_id, s_uac_device->mic_buf_read, s_uac_device->mic_data_size);
        s_uac_device->mic_data_size = 0;
        consumed = true;
    }
    UAC_EXIT_CRITICAL();
    if (consumed) {
        BaseType_t wake = pdFALSE;
        vTaskNotifyGiveFromISR(s_uac_device->mic_task_handle, &wake);
        if (wake) portYIELD_FROM_ISR();
    }

    return true;
}

#if SPEAK_CHANNEL_NUM
#if CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL
static void usb_spk_task(void *pvParam)
{
    (void)pvParam;
    const TickType_t period_ticks = pdMS_TO_TICKS(1000u * SPK_PERIOD_FRAMES / DEFAULT_SAMPLE_RATE);
    const TickType_t close_ticks = pdMS_TO_TICKS(CONFIG_UAC_SPK_NEW_PLAY_INTERVAL);
    configASSERT(period_ticks > 0);
    uint8_t *pcm = (uint8_t *)s_uac_spk_pcm;
    bool playing = false;
    unsigned generation = 0;
    for (;;) {
        /* Arm before reading the FIFO. A completion racing with the wait leaves
         * a notification pending. Drain consecutive full periods without sleeping. */
        atomic_store_explicit(&spk_wake_queued, false, memory_order_relaxed);
        UAC_ENTER_CRITICAL();
        const bool active = s_uac_device->spk_active && !s_uac_device->spk_suspended;
        const unsigned current = s_uac_device->spk_generation;
        UAC_EXIT_CRITICAL();
        const uint16_t available = active ? tud_audio_available() : 0;
        const TickType_t last_packet = atomic_load_explicit(&spk_last_packet_tick, memory_order_relaxed);
        const TickType_t idle_ticks = xTaskGetTickCount() - last_packet;
        if (playing && (!active || generation != current || (!available && idle_ticks >= close_ticks))) {
            if (s_uac_device->user_cfg.spk_close_cb)
                s_uac_device->user_cfg.spk_close_cb(s_uac_device->user_cfg.cb_ctx);
            playing = false;
        }
        generation = current;
        if (active && s_uac_device->user_cfg.output_cb) {
            uint16_t count = uac_speaker_period_read(available, SPK_PERIOD_BYTES,
                CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX, idle_ticks, period_ticks);
            if (count) {
                s_uac_device->output_generation = current;
                if (uac_device_spk_batch_current()) {
                    count = tud_audio_read(pcm, count);
                    if (count) {
                        playing = true;
                        s_uac_device->user_cfg.output_cb(pcm, count, s_uac_device->user_cfg.cb_ctx);
                    }
                }
                continue;
            }
        }
        ulTaskNotifyTake(pdTRUE, active ? period_ticks : close_ticks);
    }
}
#else
static void usb_spk_task(void *pvParam)
{
    (void)pvParam;
    const uint16_t packet_bytes = DEFAULT_SAMPLE_RATE / 1000 *
        CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX;
    const uint16_t start_bytes = SPK_INTERVAL_MS * packet_bytes / 2;
    uint8_t *pcm = (uint8_t *)s_uac_spk_pcm;
    bool playing = false;
    unsigned generation = 0;
    for (;;) {
        bool notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CONFIG_UAC_SPK_NEW_PLAY_INTERVAL)) != 0;
        UAC_ENTER_CRITICAL();
        bool active = s_uac_device->spk_active && !s_uac_device->spk_suspended;
        unsigned current_generation = s_uac_device->spk_generation;
        UAC_EXIT_CRITICAL();
        if (playing && (!active || !notified || current_generation != generation)) {
            if (s_uac_device->user_cfg.spk_close_cb)
                s_uac_device->user_cfg.spk_close_cb(s_uac_device->user_cfg.cb_ctx);
            playing = false;
        }
        generation = current_generation;
        if (!active || !notified || !s_uac_device->user_cfg.output_cb) continue;
        uint16_t available = tu_min16(tud_audio_available(), UAC_SPK_SERVICE_WINDOW_BYTES);
        uint16_t threshold = playing ? packet_bytes : start_bytes;
        if (available < threshold) continue;
        uint16_t bytes = start_bytes;
        if (playing) {
            bytes = available >= start_bytes / 2 + packet_bytes ?
                available - start_bytes / 2 : packet_bytes;
        }
        bytes -= bytes % CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX;
        bytes = tud_audio_read(pcm, bytes);
        if (!bytes) continue;
        playing = true;
        s_uac_device->output_generation = generation;
        s_uac_device->user_cfg.output_cb(pcm, bytes, s_uac_device->user_cfg.cb_ctx);
    }
}
#endif /* V6 period batching */
#endif

#if MIC_CHANNEL_NUM
static void usb_mic_task(void *pvParam)
{
    uint32_t generation = 0;
    const TickType_t interval = pdMS_TO_TICKS(MIC_INTERVAL_MS);
    configASSERT(interval > 0);
    while (1) {
        UAC_ENTER_CRITICAL();
        uint32_t current = s_uac_device->mic_generation;
        bool active = s_uac_device->mic_active && !s_uac_device->mic_suspended;
        size_t wanted = MIC_INTERVAL_MS * s_uac_device->mic_bytes_per_ms;
        bool pending = s_uac_device->mic_data_size > 0;
        UAC_EXIT_CRITICAL();
        if (current != generation) {
            if (s_uac_device->user_cfg.mic_close_cb &&
                s_uac_device->user_cfg.mic_close_cb(s_uac_device->user_cfg.cb_ctx) != ESP_OK) {
                vTaskDelay(interval);
                continue;
            }
            generation = current;
        }
        if (!active) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        /* The capture clock and USB SOF are independent. Refill as soon as
         * the previous batch has entered the USB FIFO. */
        if (pending) {
            ulTaskNotifyTake(pdTRUE, interval);
            continue;
        }
        size_t bytes = 0;
        if (s_uac_device->user_cfg.input_cb &&
            s_uac_device->user_cfg.input_cb(s_uac_device->mic_buf_write, wanted, &bytes,
                                             s_uac_device->user_cfg.cb_ctx) == ESP_OK &&
            bytes > 0 && bytes <= wanted) {
            UAC_ENTER_CRITICAL();
            if (s_uac_device->mic_active && generation == s_uac_device->mic_generation) {
                uint8_t *previous = s_uac_device->mic_buf_read;
                s_uac_device->mic_buf_read = s_uac_device->mic_buf_write;
                s_uac_device->mic_buf_write = previous;
                s_uac_device->mic_data_size = bytes;
            }
            UAC_EXIT_CRITICAL();
        } else {
            vTaskDelay(interval);
        }
    }
}
#endif

esp_err_t uac_device_init(uac_device_config_t *config)
{
    ESP_RETURN_ON_FALSE(config != NULL, ESP_ERR_INVALID_ARG, TAG, "config is NULL");
    if (s_uac_device != NULL) {
        ESP_LOGW(TAG, "uac device already initialized");
        return ESP_OK;
    }
    s_uac_state = (uac_device_t){ .user_cfg = *config, .current_sample_rate = DEFAULT_SAMPLE_RATE };
    s_uac_device = &s_uac_state;
#if MIC_CHANNEL_NUM
    s_uac_device->mic_buf_write = s_uac_mic_pcm[0];
    s_uac_device->mic_buf_read = s_uac_mic_pcm[1];
#endif

#if CONFIG_USB_DEVICE_UAC_AS_PART
    s_uac_device->spk_itf_num = config->spk_itf_num;
    s_uac_device->mic_itf_num = config->mic_itf_num;
#else
#if SPEAK_CHANNEL_NUM
    s_uac_device->spk_itf_num = ITF_NUM_AUDIO_STREAMING_SPK;
#endif
#if MIC_CHANNEL_NUM
    s_uac_device->mic_itf_num = ITF_NUM_AUDIO_STREAMING_MIC;
#endif
#endif

    /* Workers must exist before an owned USB stack can enumerate. The composite
     * BSP starts its own USB stack only after this function returns success. */
    esp_err_t result = ESP_ERR_NO_MEM;
#if MIC_CHANNEL_NUM
    if (xTaskCreatePinnedToCore(usb_mic_task, "usb_mic_task", 4096, NULL, CONFIG_UAC_MIC_TASK_PRIORITY,
                                &s_uac_device->mic_task_handle, CONFIG_UAC_MIC_TASK_CORE == -1 ? tskNO_AFFINITY : CONFIG_UAC_MIC_TASK_CORE) != pdPASS) {
        goto failed;
    }
#endif
#if SPEAK_CHANNEL_NUM
    if (xTaskCreatePinnedToCore(usb_spk_task, "usb_spk_task", 4096, NULL, CONFIG_UAC_SPK_TASK_PRIORITY,
                                &s_uac_device->spk_task_handle, CONFIG_UAC_SPK_TASK_CORE == -1 ? tskNO_AFFINITY : CONFIG_UAC_SPK_TASK_CORE) != pdPASS) {
        goto failed;
    }
#endif
    if (!config->skip_tinyusb_init) {
        result = usb_phy_init();
        if (result != ESP_OK) goto failed;
        if (!tusb_init()) {
            result = ESP_FAIL;
            goto failed;
        }
        if (xTaskCreatePinnedToCore(tusb_device_task, "TinyUSB", 4096, NULL, CONFIG_UAC_TINYUSB_TASK_PRIORITY,
                                    NULL, CONFIG_UAC_TINYUSB_TASK_CORE == -1 ? tskNO_AFFINITY : CONFIG_UAC_TINYUSB_TASK_CORE) != pdPASS) {
            tusb_deinit(TUD_OPT_RHPORT);
            result = ESP_ERR_NO_MEM;
            goto failed;
        }
    }

    ESP_LOGI(TAG, "UAC Device Start, Version: %d.%d.%d", USB_DEVICE_UAC_VER_MAJOR, USB_DEVICE_UAC_VER_MINOR, USB_DEVICE_UAC_VER_PATCH);
    return ESP_OK;

failed:
    if (s_uac_device->phy_hdl) usb_del_phy(s_uac_device->phy_hdl);
    if (s_uac_device->spk_task_handle) vTaskDelete(s_uac_device->spk_task_handle);
    if (s_uac_device->mic_task_handle) vTaskDelete(s_uac_device->mic_task_handle);
    s_uac_device = NULL;
    return result;
}
