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
#include "uac_speaker_ring.h"
#include "uac_speaker.h"
#include "uac_clock_control.h"

static const char *TAG = "usbd_uac";

/* Completion and steady-state submission are observed on the USB IRQ path.
 * The startup ZLP completes here, but is queued by SET_INTERFACE separately. */
static atomic_uint mic_queued_empty;
static atomic_uint mic_rejected;
static atomic_uint mic_complete_empty;
static atomic_uint mic_failed;
static atomic_uint mic_data_packets;
static atomic_uint s_mic_short_reads;
static atomic_bool s_mic_fifo_reset;
/* Host-set SV Mic master mute. Cleared on boot and on every attach/detach;
 * an interface close keeps it so a reopening app stays muted. */
static atomic_bool mic_muted;

void uac_device_mic_set_mute(bool muted)
{
    atomic_store_explicit(&mic_muted, muted, memory_order_relaxed);
}

bool uac_device_mic_muted(void)
{
    return atomic_load_explicit(&mic_muted, memory_order_relaxed);
}

/* Only the IN completion path can discard queued PCM without racing its reader. */
bool sv_uac_mic_take_fifo_reset(void)
{
    return atomic_exchange_explicit(&s_mic_fifo_reset, false, memory_order_acq_rel);
}

void sv_uac_mic_note_short_read(void)
{
    atomic_fetch_add_explicit(&s_mic_short_reads, 1, memory_order_relaxed);
}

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
        .short_reads = atomic_load_explicit(&s_mic_short_reads, memory_order_relaxed),
    };
}

static atomic_uint speaker_usb_bytes;
static atomic_uint s_spk_failed;
static atomic_uint s_spk_empty;
static atomic_uint s_spk_rearm_failed;
static atomic_uint s_spk_overwritten_frames;
static atomic_uint s_spk_expanded;
static atomic_uint s_spk_compressed;

void sv_uac_spk_note_transfer(bool success, uint16_t bytes, bool rearmed)
{
    if (!success) {
        atomic_fetch_add_explicit(&s_spk_failed, 1, memory_order_relaxed);
    } else if (!bytes) {
        atomic_fetch_add_explicit(&s_spk_empty, 1, memory_order_relaxed);
    }
    if (!rearmed) {
        atomic_fetch_add_explicit(&s_spk_rearm_failed, 1, memory_order_relaxed);
    }
}

uac_spk_transfer_stats_t uac_device_spk_transfer_stats(void)
{
    return (uac_spk_transfer_stats_t){
        .failed = atomic_load_explicit(&s_spk_failed, memory_order_relaxed),
        .empty = atomic_load_explicit(&s_spk_empty, memory_order_relaxed),
        .rearm_failed = atomic_load_explicit(&s_spk_rearm_failed, memory_order_relaxed),
        .overwritten_frames = atomic_load_explicit(&s_spk_overwritten_frames, memory_order_relaxed),
        .expanded = atomic_load_explicit(&s_spk_expanded, memory_order_relaxed),
        .compressed = atomic_load_explicit(&s_spk_compressed, memory_order_relaxed),
    };
}

#if CONFIG_SLASHVIBE_BOARD_SCREEN_P4 && SPEAK_CHANNEL_NUM
#include "bsp/speaker_playback.h"
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL && defined(UAC_SPK_RING_BYTES)
#define UAC_SPK_CLOCK_CONTROL 1
#else
#define UAC_SPK_CLOCK_CONTROL 0
#endif
enum { SPK_PERIOD_FRAMES = SV_SPEAKER_DMA_FRAMES, SPK_PERIOD_BYTES = SPK_PERIOD_FRAMES * CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX };
_Static_assert(SPK_PERIOD_BYTES <= UAC_SPK_SERVICE_WINDOW_BYTES, "playback period must fit the PCM staging block");
#if defined(UAC_SPK_RING_BYTES)
_Static_assert(!CFG_TUD_EDPT_DEDICATED_HWFIFO, "speaker ring needs the linear USB DMA buffer");
_Static_assert(UAC_SPK_RING_BYTES >= SPK_PERIOD_BYTES &&
               UAC_SPK_RING_BYTES % CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX == 0,
               "speaker ring needs space for at least one whole PCM period");
static SV_UAC_PCM_STORAGE uint8_t s_spk_ring_pcm[UAC_SPK_RING_BYTES];
static uac_speaker_ring_t s_spk_ring;
#else
_Static_assert(SPK_PERIOD_BYTES <= CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ, "playback period must fit the USB FIFO");
#endif
static atomic_uint spk_last_packet_tick;
static atomic_bool spk_wake_queued;
#endif
static atomic_uint speaker_fifo_need_peak;

/* Called by the sole USB producer. A peak above capacity indicates lost PCM. */
void sv_uac_spk_fifo_note_write(uint32_t needed)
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
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    uint16_t mic_threshold;
#endif
    int spk_itf_num;
    int mic_itf_num;
    uint8_t mic_resolution;
    TaskHandle_t mic_task_handle;
    TaskHandle_t spk_task_handle;
    size_t mic_bytes_per_ms;
    uint32_t spk_sample_rate_hz;
    bool spk_active;
    bool spk_suspended;
    unsigned spk_generation;
    unsigned output_generation; /* Last batch dispatched by the sole playback worker. */
    uint32_t mic_generation;
    bool mic_active;
    bool mic_suspended;
    bool mic_resume_live;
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

/* Alt changes, reset and suspend all invalidate the previous batch.
 * The caller holds s_mux. Worker notifications stay outside the lock. */
static void reset_mic_batch_locked(void)
{
    s_uac_device->mic_data_size = 0;
    ++s_uac_device->mic_generation;
}

static void reset_speaker_batch_locked(void)
{
    ++s_uac_device->spk_generation;
#if defined(UAC_SPK_RING_BYTES)
    s_spk_ring = (uac_speaker_ring_t){0};
#endif
}

#if defined(UAC_SPK_RING_BYTES)
/* The USB ISR and playback task copy at most one packet or period per lock.
 * Alt setting and suspend transitions clear the ring under this same lock. */
uint16_t sv_uac_spk_ring_receive_isr(const uint8_t *pcm, uint16_t bytes)
{
    portENTER_CRITICAL_ISR(&s_mux);
    if (s_uac_device->spk_active && !s_uac_device->spk_suspended &&
        bytes > 0 && bytes <= CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX &&
        bytes % CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX == 0) {
        const size_t needed = s_spk_ring.count + bytes;
        sv_uac_spk_fifo_note_write((uint32_t)needed);
        if (needed > sizeof(s_spk_ring_pcm)) {
            const unsigned lost = (needed - sizeof(s_spk_ring_pcm)) /
                                  CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX;
            atomic_fetch_add_explicit(&s_spk_overwritten_frames, lost, memory_order_relaxed);
        }
        uac_speaker_ring_write(&s_spk_ring, s_spk_ring_pcm, sizeof(s_spk_ring_pcm), pcm, bytes);
        atomic_store_explicit(&spk_last_packet_tick, xTaskGetTickCountFromISR(), memory_order_relaxed);
    }
    const size_t level = s_spk_ring.count;
    portEXIT_CRITICAL_ISR(&s_mux);
    /* Preserve the feedback range of the 4 KiB FIFO even after a long stall. */
    return (uint16_t)(level < UAC_SPK_FEEDBACK_LEVEL_MAX ? level : UAC_SPK_FEEDBACK_LEVEL_MAX);
}
#endif

/* Composite device lifecycle is owned by the BSP. The mic task owns the
 * source callback, including release of a partially consumed PCM frame. */
void uac_device_mic_reset(void)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    s_uac_device->mic_active = false;
    s_uac_device->mic_suspended = false;
    s_uac_device->mic_resume_live = false;
    atomic_store_explicit(&s_mic_fifo_reset, false, memory_order_release);
    reset_mic_batch_locked();
    UAC_EXIT_CRITICAL();
    if (s_uac_device->mic_task_handle) xTaskNotifyGive(s_uac_device->mic_task_handle);
}

void uac_device_mic_suspend(bool suspended)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    if (s_uac_device->mic_suspended == suspended) {
        UAC_EXIT_CRITICAL();
        return;
    }
    if (suspended && s_uac_device->mic_active) {
        atomic_store_explicit(&s_mic_fifo_reset, true, memory_order_release);
    }
    s_uac_device->mic_resume_live = !suspended && s_uac_device->mic_active;
    s_uac_device->mic_suspended = suspended;
    reset_mic_batch_locked();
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
    reset_speaker_batch_locked();
    UAC_EXIT_CRITICAL();
    if (s_uac_device->spk_task_handle) xTaskNotifyGive(s_uac_device->spk_task_handle);
}

void uac_device_spk_suspend(bool suspended)
{
    if (!s_uac_device) return;
    UAC_ENTER_CRITICAL();
    if (s_uac_device->spk_suspended == suspended) {
        UAC_EXIT_CRITICAL();
        return;
    }
    s_uac_device->spk_suspended = suspended;
    reset_speaker_batch_locked();
    UAC_EXIT_CRITICAL();
    if (s_uac_device->spk_task_handle) xTaskNotifyGive(s_uac_device->spk_task_handle);
}

uint32_t uac_device_spk_batch_sample_rate(void)
{
    UAC_ENTER_CRITICAL();
    const bool valid = s_uac_device && s_uac_device->spk_active && !s_uac_device->spk_suspended &&
                       s_uac_device->spk_generation == s_uac_device->output_generation;
    const uint32_t rate_hz = valid ? s_uac_device->spk_sample_rate_hz : 0;
    UAC_EXIT_CRITICAL();
    return rate_hz;
}

bool uac_device_spk_batch_current(void)
{
    return uac_device_spk_batch_sample_rate() != 0;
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

#if SPEAK_CHANNEL_NUM
static uint32_t speaker_clock_sample_rate(void)
{
    UAC_ENTER_CRITICAL();
    const uint32_t rate_hz = s_uac_device->spk_sample_rate_hz;
    UAC_EXIT_CRITICAL();
    return rate_hz;
}
#endif

static uint32_t clock_sample_rate(uint8_t entity_id)
{
#if MIC_CHANNEL_NUM
    if (entity_id == UAC2_ENTITY_MIC_CLOCK) {
        return UAC_MIC_SAMPLE_RATE;
    }
#endif
#if SPEAK_CHANNEL_NUM
    if (entity_id == UAC2_ENTITY_SPK_CLOCK) {
        return speaker_clock_sample_rate();
    }
#endif
    return 0;
}

static bool tud_audio_clock_get_request(uint8_t rhport, audio_control_request_t const *request,
                                        uint32_t rate_hz)
{
    const tusb_control_request_t *setup = (const tusb_control_request_t *)request;
    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_4_t current = { .bCur = (int32_t)tu_htole32(rate_hz) };
            return tud_audio_buffer_and_schedule_control_xfer(rhport, setup, &current, sizeof(current));
        }
        if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_4_n_t(2) range = {
                .wNumSubRanges = tu_htole16(1),
                .subrange = {{
                    .bMin = (int32_t)tu_htole32(rate_hz),
                    .bMax = (int32_t)tu_htole32(rate_hz),
                }},
            };
            size_t size = sizeof(range.wNumSubRanges) + sizeof(range.subrange[0]);
#if CONFIG_UAC_SPEAKER_ENABLE_44100
            if (request->bEntityID == UAC2_ENTITY_SPK_CLOCK) {
                range.wNumSubRanges = tu_htole16(2);
                range.subrange[0].bMin = (int32_t)tu_htole32(UAC_SPK_ALT_RATE);
                range.subrange[0].bMax = range.subrange[0].bMin;
                range.subrange[1].bMin = (int32_t)tu_htole32(UAC_SPK_DEFAULT_RATE);
                range.subrange[1].bMax = range.subrange[1].bMin;
                size = sizeof(range);
            }
#endif
            return tud_audio_buffer_and_schedule_control_xfer(rhport, setup, &range, (uint16_t)size);
        }
    } else if (request->bControlSelector == AUDIO_CS_CTRL_CLK_VALID &&
               request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t valid = { .bCur = 1 };
        return tud_audio_buffer_and_schedule_control_xfer(rhport, setup, &valid, sizeof(valid));
    }

    TU_LOG1("Clock get request not supported, entity = %u, selector = %u, request = %u\r\n",
            request->bEntityID, request->bControlSelector, request->bRequest);
    return false;
}

static bool tud_audio_clock_set_request(audio_control_request_t const *request, const uint8_t *buf,
                                        uint32_t rate_hz)
{
    TU_VERIFY(request->bRequest == AUDIO_CS_REQ_CUR);
    TU_VERIFY(request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ);
    TU_VERIFY(tu_le16toh(request->wLength) == sizeof(audio_control_cur_4_t));
    const uint32_t requested_hz = tu_le32toh(tu_unaligned_read32(buf));
#if CONFIG_UAC_SPEAKER_ENABLE_44100
    if (request->bEntityID == UAC2_ENTITY_SPK_CLOCK) {
        if (requested_hz != UAC_SPK_DEFAULT_RATE && requested_hz != UAC_SPK_ALT_RATE) {
            return false;
        }
        /* The host closes the old alternate setting before changing its clock. */
        UAC_ENTER_CRITICAL();
        const bool allowed = !s_uac_device->spk_active || rate_hz == requested_hz;
        if (allowed) {
            s_uac_device->spk_sample_rate_hz = requested_hz;
        }
        UAC_EXIT_CRITICAL();
        return allowed;
    }
#endif
    return requested_hz == rate_hz;
}

#if SPEAK_CHANNEL_NUM
void tud_audio_feedback_params_cb(uint8_t func_id, uint8_t alt_itf, audio_feedback_params_t* feedback_param)
{
    (void)alt_itf;
    // Set feedback method to fifo counting
    feedback_param->method = AUDIO_FEEDBACK_METHOD_FIFO_COUNT;
    feedback_param->fifo_count.fifo_threshold = UAC_SPK_SERVICE_WINDOW_BYTES / 2;
    feedback_param->sample_freq = speaker_clock_sample_rate();

    /* Feedback can be polled before the host sends its first PCM packet. */
    const unsigned frames_per_second = tud_speed_get() == TUSB_SPEED_HIGH ? 8000 : 1000;
    (void)tud_audio_n_fb_set(func_id,
        (uint32_t)(((uint64_t)feedback_param->sample_freq << 16) / frames_per_second));

    ESP_LOGD(TAG, "Feedback method: %d, sample freq: %"PRIu32"", feedback_param->method, feedback_param->sample_freq);
}

#endif

#if MIC_CHANNEL_NUM
/* Only master (channel 0) mute is declared; everything else stalls. */
static bool mic_feature_unit_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    TU_VERIFY(request->bChannelNumber == 0 && request->bControlSelector == AUDIO_FU_CTRL_MUTE &&
              request->bRequest == AUDIO_CS_REQ_CUR);
    audio_control_cur_1_t mute = {.bCur = uac_device_mic_muted() ? 1 : 0};
    return tud_audio_buffer_and_schedule_control_xfer(rhport,
                                                      (tusb_control_request_t const *)request,
                                                      &mute, sizeof(mute));
}

static bool mic_feature_unit_set_request(audio_control_request_t const *request, uint8_t const *buf)
{
    TU_VERIFY(request->bChannelNumber == 0 && request->bControlSelector == AUDIO_FU_CTRL_MUTE &&
              request->bRequest == AUDIO_CS_REQ_CUR);
    TU_VERIFY(tu_le16toh(request->wLength) == sizeof(audio_control_cur_1_t));
    uac_device_mic_set_mute(((audio_control_cur_1_t const *)buf)->bCur != 0);
    ESP_LOGI(TAG, "SV Mic mute %d", uac_device_mic_muted());
    return true;
}
#endif

#if SPEAK_CHANNEL_NUM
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
        TU_VERIFY(tu_le16toh(request->wLength) == sizeof(audio_control_cur_1_t));
        TU_VERIFY(buf[0] <= 1);
        s_uac_device->mute[request->bChannelNumber] = buf[0];
        TU_LOG1("Set speaker channel %d Mute: %d\r\n", request->bChannelNumber, s_uac_device->mute[request->bChannelNumber]);
        if (s_uac_device->user_cfg.set_mute_cb) {
            bool muted = buf[0] != 0;
#if SPEAK_CHANNEL_NUM == 1
            muted = uac_speaker_mute(s_uac_device->mute);
#endif
            s_uac_device->user_cfg.set_mute_cb(muted, s_uac_device->user_cfg.cb_ctx);
        }

        return true;
    } else if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        TU_VERIFY(tu_le16toh(request->wLength) == sizeof(audio_control_cur_2_t));
        const int16_t value = (int16_t)tu_le16toh(tu_unaligned_read16(buf));
        TU_VERIFY(uac_speaker_volume_valid(value));
        s_uac_device->volume[request->bChannelNumber] = value;
#if SPEAK_CHANNEL_NUM == 1
        if (s_uac_device->user_cfg.set_gain_q15_cb) {
            uint16_t gain = uac_speaker_gain_q15(s_uac_device->volume[0], s_uac_device->volume[1]);
            s_uac_device->user_cfg.set_gain_q15_cb(gain, s_uac_device->user_cfg.cb_ctx);
            return true;
        }
#endif
        if (s_uac_device->user_cfg.set_volume_cb) {
            const unsigned volume = value == INT16_MIN ? 0u : (unsigned)(value / 256 + 50) * 2u;
            s_uac_device->user_cfg.set_volume_cb(volume, s_uac_device->user_cfg.cb_ctx);
        }
        return true;
    } else {
        TU_LOG1("Feature unit set request not supported, entity = %u, selector = %u, request = %u\r\n",
                request->bEntityID, request->bControlSelector, request->bRequest);
        return false;
    }
}
#endif

//--------------------------------------------------------------------+
// Application Callback API Implementations
//--------------------------------------------------------------------+

// Invoked when audio class specific get request received for an entity
bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;

    const uint32_t rate_hz = clock_sample_rate(request->bEntityID);
    if (rate_hz) {
        return tud_audio_clock_get_request(rhport, request, rate_hz);
    }
#if SPEAK_CHANNEL_NUM
    if (request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT) {
        return tud_audio_feature_unit_get_request(rhport, request);
    }
#endif
#if MIC_CHANNEL_NUM
    if (request->bEntityID == UAC2_ENTITY_MIC_FEATURE_TERMINAL) {
        return mic_feature_unit_get_request(rhport, request);
    }
#endif
    TU_LOG1("Get request not handled, entity = %d, selector = %d, request = %d\r\n",
            request->bEntityID, request->bControlSelector, request->bRequest);

    return false;
}

// Invoked when audio class specific set request received for an entity
bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request, uint8_t *buf)
{
    (void)rhport;
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;

#if SPEAK_CHANNEL_NUM
    if (request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT) {
        return tud_audio_feature_unit_set_request(rhport, request, buf);
    }
#endif
#if MIC_CHANNEL_NUM
    if (request->bEntityID == UAC2_ENTITY_MIC_FEATURE_TERMINAL) {
        return mic_feature_unit_set_request(request, buf);
    }
#endif
    const uint32_t rate_hz = clock_sample_rate(request->bEntityID);
    if (rate_hz) {
        return tud_audio_clock_set_request(request, buf, rate_hz);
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
        reset_speaker_batch_locked();
        UAC_EXIT_CRITICAL();
        xTaskNotifyGive(s_uac_device->spk_task_handle);
    }
#endif

#if MIC_CHANNEL_NUM
    if (s_uac_device->mic_itf_num == itf && alt == 1) {
        UAC_ENTER_CRITICAL();
        atomic_store_explicit(&s_mic_fifo_reset, false, memory_order_release);
        reset_mic_batch_locked();
        s_uac_device->mic_resolution = mic_resolutions_per_format[alt - 1];
        s_uac_device->mic_active = true;
        s_uac_device->mic_resume_live = false;
        s_uac_device->mic_bytes_per_ms = UAC_MIC_SAMPLE_RATE / 1000 *
            CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_TX;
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
#if CONFIG_SLASHVIBE_BOARD_SCREEN_P4
    if (!n_bytes_received) return true;
#if defined(UAC_SPK_RING_BYTES)
    portENTER_CRITICAL_ISR(&s_mux);
    const bool ready = s_spk_ring.count >= SPK_PERIOD_BYTES;
    portEXIT_CRITICAL_ISR(&s_mux);
#else
    atomic_store_explicit(&spk_last_packet_tick, xTaskGetTickCountFromISR(), memory_order_relaxed);
    const bool ready = tud_audio_n_available(func_id) >= SPK_PERIOD_BYTES;
#endif
    if (!ready ||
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
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
        /* Only the IN completion path updates the live TinyUSB selector. */
        if (s_uac_device->mic_threshold) {
            tud_audio_n_set_ep_in_fifo_threshold(func_id, s_uac_device->mic_threshold);
        }
#endif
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
#if CONFIG_SLASHVIBE_BOARD_SCREEN_P4
typedef struct {
    bool active;
    bool drained;
    unsigned generation;
    size_t available;
    TickType_t idle_ticks;
    TickType_t period_ticks;
} speaker_snapshot_t;

static speaker_snapshot_t speaker_snapshot(TickType_t last_output_tick, TickType_t close_ticks)
{
    /* Arm wakeups before checking the FIFO so arrivals before the wait still wake this task. */
    atomic_store_explicit(&spk_wake_queued, false, memory_order_relaxed);
    UAC_ENTER_CRITICAL();
    speaker_snapshot_t input = {
        .active = s_uac_device->spk_active && !s_uac_device->spk_suspended,
        .generation = s_uac_device->spk_generation,
    };
    const uint32_t rate_hz = s_uac_device->spk_sample_rate_hz;
#if defined(UAC_SPK_RING_BYTES)
    input.available = input.active ? s_spk_ring.count : 0;
    const TickType_t last_packet = atomic_load_explicit(&spk_last_packet_tick, memory_order_relaxed);
    UAC_EXIT_CRITICAL();
#else
    UAC_EXIT_CRITICAL();
    input.available = input.active ? tud_audio_available() : 0;
    const TickType_t last_packet = atomic_load_explicit(&spk_last_packet_tick, memory_order_relaxed);
#endif
    const TickType_t now = xTaskGetTickCount();
    input.idle_ticks = now - last_packet;
    const uint32_t period_ms = (1000u * SPK_PERIOD_FRAMES + rate_hz - 1) / rate_hz;
    input.period_ticks = pdMS_TO_TICKS(period_ms);
    configASSERT(input.period_ticks > 0);
    /* Let the final DMA batch play after the FIFO drains. */
    input.drained = !input.available && input.idle_ticks >= close_ticks &&
                    now - last_output_tick >= close_ticks;
    return input;
}

static uint16_t read_speaker_pcm(unsigned generation, uint8_t *pcm, uint16_t count, int skew)
{
#if !UAC_SPK_CLOCK_CONTROL
    (void)skew;
#endif
    s_uac_device->output_generation = generation;
#if defined(UAC_SPK_RING_BYTES)
    UAC_ENTER_CRITICAL();
    if (s_uac_device->spk_generation == generation) {
        uac_speaker_ring_read(&s_spk_ring, s_spk_ring_pcm, sizeof(s_spk_ring_pcm), pcm, count);
    } else {
        count = 0;
    }
    UAC_EXIT_CRITICAL();
#endif
    if (!count || !uac_device_spk_batch_current()) {
        return 0;
    }
#if !defined(UAC_SPK_RING_BYTES)
    count = tud_audio_read(pcm, count);
#elif UAC_SPK_CLOCK_CONTROL
    if (skew) {
        uac_speaker_interpolate((int16_t *)pcm, SPK_PERIOD_FRAMES, skew);
        count = SPK_PERIOD_BYTES;
        atomic_fetch_add_explicit(skew < 0 ? &s_spk_expanded : &s_spk_compressed,
                                  1, memory_order_relaxed);
    }
#endif
    return count;
}

static void usb_spk_task(void *pvParam)
{
    (void)pvParam;
    const TickType_t close_ticks = pdMS_TO_TICKS(CONFIG_UAC_SPK_NEW_PLAY_INTERVAL);
    uint8_t *pcm = (uint8_t *)s_uac_spk_pcm;
    uac_speaker_route_t route = {0};
#if UAC_SPK_CLOCK_CONTROL
    _Static_assert(CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX == sizeof(int16_t) &&
                   SPK_PERIOD_BYTES + sizeof(int16_t) <= sizeof(s_uac_spk_pcm), "V7 mono staging");
    uac_speaker_clock_t clock = {0};
#endif
    bool release_requested = false;
    TickType_t last_output_tick = 0;
    for (;;) {
        const speaker_snapshot_t input = speaker_snapshot(last_output_tick, close_ticks);
        const TickType_t period_ticks = input.period_ticks;
        const TickType_t idle_ticks = input.idle_ticks;
        if (!uac_speaker_route_ready(&route, input.generation,
                                     !input.active || input.drained || release_requested,
                                     s_uac_device->user_cfg.spk_close_cb,
                                     s_uac_device->user_cfg.cb_ctx)) {
            if (route.close_failures < UAC_SPEAKER_CLOSE_LIMIT) {
                vTaskDelay(period_ticks);
            } else {
                /* Stop packet-driven wakes until a lifecycle transition. */
                atomic_store_explicit(&spk_wake_queued, true, memory_order_relaxed);
                ulTaskNotifyTake(pdTRUE, close_ticks);
            }
            continue;
        }
        release_requested = false;
        if (!input.active || !s_uac_device->user_cfg.output_cb) {
            ulTaskNotifyTake(pdTRUE, input.active ? period_ticks : close_ticks);
            continue;
        }

        uint16_t count = uac_speaker_period_read(input.available, SPK_PERIOD_BYTES,
            CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX, idle_ticks, period_ticks);
        int skew = 0;
#if UAC_SPK_CLOCK_CONTROL
        skew = uac_speaker_adjust_read(&clock, route.playing, idle_ticks >= period_ticks,
                                       input.available, SPK_PERIOD_BYTES, &count);
#endif
        if (!count) {
            ulTaskNotifyTake(pdTRUE, period_ticks);
            continue;
        }
        count = read_speaker_pcm(input.generation, pcm, count, skew);
        if (!count) {
            continue;
        }
        route.playing = true;
        esp_err_t result = s_uac_device->user_cfg.output_cb(pcm, count, s_uac_device->user_cfg.cb_ctx);
        release_requested = result == ESP_ERR_NOT_ALLOWED;
        last_output_tick = xTaskGetTickCount();
    }
}
#else
static void usb_spk_task(void *pvParam)
{
    (void)pvParam;
    const uint16_t packet_bytes = UAC_SPK_DEFAULT_RATE / 1000 *
        CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX;
    const uint16_t start_bytes = SPK_INTERVAL_MS * packet_bytes / 2;
    uint8_t *pcm = (uint8_t *)s_uac_spk_pcm;
    uac_speaker_route_t route = {0};
    for (;;) {
        bool notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CONFIG_UAC_SPK_NEW_PLAY_INTERVAL)) != 0;
        UAC_ENTER_CRITICAL();
        bool active = s_uac_device->spk_active && !s_uac_device->spk_suspended;
        unsigned current_generation = s_uac_device->spk_generation;
        UAC_EXIT_CRITICAL();
        if (!uac_speaker_route_ready(&route, current_generation, !active || !notified,
                                     s_uac_device->user_cfg.spk_close_cb,
                                     s_uac_device->user_cfg.cb_ctx)) {
            continue;
        }
        if (!active || !notified || !s_uac_device->user_cfg.output_cb) continue;
        uint16_t available = tu_min16(tud_audio_available(), UAC_SPK_SERVICE_WINDOW_BYTES);
        uint16_t threshold = route.playing ? packet_bytes : start_bytes;
        if (available < threshold) continue;
        uint16_t bytes = start_bytes;
        if (route.playing) {
            bytes = available >= start_bytes / 2 + packet_bytes ?
                available - start_bytes / 2 : packet_bytes;
        }
        bytes -= bytes % CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_RX;
        bytes = tud_audio_read(pcm, bytes);
        if (!bytes) continue;
        route.playing = true;
        s_uac_device->output_generation = current_generation;
        s_uac_device->user_cfg.output_cb(pcm, bytes, s_uac_device->user_cfg.cb_ctx);
    }
}
#endif /* Screen P4 period batching */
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
        const bool resume_live = s_uac_device->mic_resume_live;
        size_t wanted = MIC_INTERVAL_MS * s_uac_device->mic_bytes_per_ms;
        bool pending = s_uac_device->mic_data_size > 0;
        UAC_EXIT_CRITICAL();
        if (current != generation) {
            if (s_uac_device->user_cfg.mic_close_cb &&
                s_uac_device->user_cfg.mic_close_cb(s_uac_device->user_cfg.cb_ctx,
                                                    resume_live) != ESP_OK) {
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
            /* Muted: keep the stream and its pacing, send silence. */
            if (uac_device_mic_muted()) memset(s_uac_device->mic_buf_write, 0, bytes);
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
            _Static_assert(UAC_MIC_SAMPLE_RATE == 32000 && MIC_INTERVAL_MS == 10 &&
                           CFG_TUD_AUDIO_FUNC_1_FORMAT_1_FRAME_SZ_TX == 2, "V7 mic format");
            uint16_t threshold = 0;
            if (s_uac_device->user_cfg.mic_buffered_samples) {
                threshold = uac_mic_threshold_bytes(s_uac_device->user_cfg.mic_buffered_samples(),
                                                   CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ);
            }
#endif
            UAC_ENTER_CRITICAL();
            if (s_uac_device->mic_active && generation == s_uac_device->mic_generation) {
                uint8_t *previous = s_uac_device->mic_buf_read;
                s_uac_device->mic_buf_read = s_uac_device->mic_buf_write;
                s_uac_device->mic_buf_write = previous;
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
                s_uac_device->mic_threshold = threshold;
#endif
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
    s_uac_state = (uac_device_t){
        .user_cfg = *config,
        .spk_sample_rate_hz = UAC_SPK_DEFAULT_RATE,
    };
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
