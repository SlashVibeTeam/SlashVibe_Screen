#include "slashvibe_mic_control_runtime.h"
#include "i2s_window.h"
#include "pcm_pool.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "telemetry.h"
#include "slashvibe_mic_ota_channel.h"
#include "slashvibe_mic_uart_tx.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

#include "bsp/mic_rx.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#if CONFIG_SLASHVIBE_MIC_TX_AUX
#include "tx_control_link.h"
#endif
#define MIC_TX_CONTROL_ENABLED CONFIG_SLASHVIBE_MIC_TX_AUX

#define MIC_AUDIO_PREROLL_MS 160u
#define MIC_AUDIO_PREROLL_FRAMES (MIC_AUDIO_PREROLL_MS / SLASHVIBE_MIC_AUDIO_FRAME_MS)
/* Capture may be filling one frame while the USB reader still owns another. */
#define MIC_AUDIO_POOL_CAPACITY (MIC_AUDIO_PREROLL_FRAMES + 2u)
#define MIC_PAIR_QUEUE_CAPACITY 8u
#define MIC_POWER_QUERY_INTERVAL_MS 5000u
#define MIC_UART_READ_BYTES 256u
#define MIC_UART_READ_TIMEOUT_MS 20u
#define MIC_UART_TX_TIMEOUT_MS 100u
#define MIC_I2S_READ_TIMEOUT_MS SV_MIC_PCM_CAPTURE_TIMEOUT_MS
#define MIC_UART_TASK_STACK_BYTES 4096u
#define MIC_I2S_TASK_STACK_BYTES 4096u
#define MIC_TASK_PRIORITY 5u

#if CONFIG_SLASHVIBE_MIC_I2S_48K_INPUT
#define MIC_I2S_INPUT_SAMPLES SLASHVIBE_MIC_AUDIO_I2S_MONO_SAMPLES
#define MIC_I2S_INPUT_RATE SLASHVIBE_MIC_AUDIO_I2S_SAMPLE_RATE_HZ
#else
#define MIC_I2S_INPUT_SAMPLES SLASHVIBE_MIC_AUDIO_MONO_SAMPLES
#define MIC_I2S_INPUT_RATE SLASHVIBE_MIC_AUDIO_SAMPLE_RATE_HZ
#endif



static const char *TAG = "mic_control";

/* CPU-owned PCM storage; the I2S driver's DMA buffers remain internal. */
static EXT_RAM_BSS_ATTR slashvibe_mic_audio_frame_t s_audio_pool[MIC_AUDIO_POOL_CAPACITY];
static EXT_RAM_BSS_ATTR int16_t
    s_mic_i2s_slot_words[MIC_I2S_INPUT_SAMPLES * SLASHVIBE_MIC_AUDIO_I2S_SLOTS_PER_SAMPLE];
#if CONFIG_SLASHVIBE_MIC_I2S_48K_INPUT
static EXT_RAM_BSS_ATTR slashvibe_mic_audio_resampler_t s_mic_i2s_resampler;
#endif
static StaticTask_t s_uart_task_state;
static StackType_t s_uart_task_stack[
    MIC_UART_TASK_STACK_BYTES / sizeof(StackType_t)];
static StaticTask_t s_i2s_task_state;
static StackType_t s_i2s_task_stack[
    MIC_I2S_TASK_STACK_BYTES / sizeof(StackType_t)];
static StaticQueue_t s_free_queue_state;
static StaticQueue_t s_ready_queue_state;
static EXT_RAM_BSS_ATTR uint8_t s_free_queue_storage[MIC_AUDIO_POOL_CAPACITY * sizeof(void *)];
static EXT_RAM_BSS_ATTR uint8_t s_ready_queue_storage[MIC_AUDIO_POOL_CAPACITY * sizeof(void *)];

static QueueHandle_t s_free_queue;
static QueueHandle_t s_ready_queue;
static StaticQueue_t s_pair_queue_state;
static uint8_t s_pair_queue_storage[MIC_PAIR_QUEUE_CAPACITY * 8u];
static QueueHandle_t s_pair_queue;
#define MIC_OTA_QUEUE_CAPACITY 8u
#define MIC_OTA_LEASE_MS 12000u
static StaticQueue_t s_ota_queue_state;
static uint8_t s_ota_queue_storage[MIC_OTA_QUEUE_CAPACITY * sizeof(slashvibe_mic_ota_record_t)];
static QueueHandle_t s_ota_queue;
static atomic_bool s_exchange_claimed;
#if MIC_TX_CONTROL_ENABLED
static sv_mic_tx_link_t s_tx_link; /* Shares s_stats_lock with the Hall reply collector. */
static atomic_uint s_tx_source;

static void reset_tx_link(void)
{
    sv_mic_tx_link_reset(&s_tx_link);
    atomic_fetch_add(&s_tx_source, 1);
}
#elif CONFIG_SLASHVIBE_MIC_AC710_COMPAT
static slashvibe_mic_hall_reply_t s_hall_reply; /* Protected by s_stats_lock. */
static slashvibe_mic_remote_collector_t s_remote_reply, s_remote_sample;
static bool s_remote_stream_blocked;
static uint8_t s_remote_token;
static uint16_t s_hall_transaction; /* Allocated by the current Hall claim owner. */
#endif
static atomic_bool s_ota_claimed;
static atomic_bool s_ota_fault;
static atomic_uint s_ota_touch_ms;
static bool s_tx_needs_delimiter;

static StaticSemaphore_t s_audio_lease_state;
static StaticSemaphore_t s_uart_tx_state;
static SemaphoreHandle_t s_audio_lease;
static SemaphoreHandle_t s_uart_tx_mutex;
static TaskHandle_t s_uart_task;
static TaskHandle_t s_i2s_task;

static slashvibe_mic_uart_protocol_t s_uart_protocol;
static slashvibe_mic_input_state_t s_input_state;
static slashvibe_mic_control_runtime_stats_t s_stats;
static uint32_t s_i2s_bus_errors;
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
static sv_mic_i2s_snapshot_t s_i2s_snapshot;
#endif
static portMUX_TYPE s_stats_lock = portMUX_INITIALIZER_UNLOCKED;
/* A short critical area is shared with statistics; the audio task does not touch LVGL. */
/* The AnalyserNode of Beam V87 calculates the RMS value using the last 1024 samples. */
#define MIC_LEVEL_WINDOW_SAMPLES 1024u
static EXT_RAM_BSS_ATTR int16_t s_audio_level_window[MIC_LEVEL_WINDOW_SAMPLES];
static uint64_t s_audio_level_sum;
static size_t s_audio_level_next;
static uint64_t s_audio_level_snapshot;
static uint32_t s_audio_level_ms;
static uint32_t s_audio_level_epoch;
static uint32_t s_audio_level_generation;
static atomic_bool s_started;
static atomic_bool s_ready;
static atomic_bool s_audio_ready;
static atomic_uint s_connection_epoch;
static atomic_uint s_audio_generation;
static uint16_t s_rx_sequence[SLASHVIBE_MIC_UART_CHANNEL_MAX + 1u];
static bool s_rx_sequence_valid[SLASHVIBE_MIC_UART_CHANNEL_MAX + 1u];
static uint16_t s_tx_sequence[SLASHVIBE_MIC_UART_CHANNEL_MAX + 1u];
static _Atomic(sv_mic_input_sink_t) s_input_sink;
static atomic_bool s_input_source_replaced;
static atomic_flag s_audio_starting = ATOMIC_FLAG_INIT;
static esp_err_t uart_send(uint8_t channel, const uint8_t *payload,
                           uint16_t payload_length);

static uint32_t now_ms(void)
{
    return (uint32_t)((uint64_t)esp_timer_get_time() / 1000u);
}

static void increment_stat(uint32_t *counter)
{
    portENTER_CRITICAL(&s_stats_lock);
    (*counter)++;
    portEXIT_CRITICAL(&s_stats_lock);
}

static bool pool_init(void)
{
    s_free_queue = xQueueCreateStatic(MIC_AUDIO_POOL_CAPACITY,
                                      sizeof(slashvibe_mic_audio_frame_t *),
                                      s_free_queue_storage,
                                      &s_free_queue_state);
    s_ready_queue = xQueueCreateStatic(MIC_AUDIO_POOL_CAPACITY,
                                       sizeof(slashvibe_mic_audio_frame_t *),
                                       s_ready_queue_storage,
                                       &s_ready_queue_state);

    s_audio_lease = xSemaphoreCreateMutexStatic(&s_audio_lease_state);
    s_pair_queue = xQueueCreateStatic(MIC_PAIR_QUEUE_CAPACITY, 8u,
                                      s_pair_queue_storage, &s_pair_queue_state);
    s_uart_tx_mutex = xSemaphoreCreateMutexStatic(&s_uart_tx_state);
    s_ota_queue = xQueueCreateStatic(MIC_OTA_QUEUE_CAPACITY,
        sizeof(slashvibe_mic_ota_record_t), s_ota_queue_storage, &s_ota_queue_state);
    if (s_free_queue == NULL || s_ready_queue == NULL ||
        s_pair_queue == NULL || s_ota_queue == NULL ||
        s_audio_lease == NULL || s_uart_tx_mutex == NULL) return false;

    for (size_t index = 0u; index < MIC_AUDIO_POOL_CAPACITY; ++index) {
        slashvibe_mic_audio_frame_t *frame = &s_audio_pool[index];
        if (xQueueSend(s_free_queue, &frame, 0) != pdPASS) return false;
    }
    return true;
}

/* Bound work to a snapshot of the queue, even if new DMA frames arrive. */
static void trim_preroll(unsigned keep)
{
    unsigned count = uxQueueMessagesWaiting(s_ready_queue);
    for (; count > keep; --count) {
        slashvibe_mic_audio_frame_t *oldest;
        if (xQueueReceive(s_ready_queue, &oldest, 0) != pdPASS) break;
        BaseType_t returned = xQueueSend(s_free_queue, &oldest, 0);
        configASSERT(returned == pdPASS);
        (void)returned;
        increment_stat(&s_stats.audio_preroll_evictions);
    }
}

void sv_mic_pcm_pool_limit_preroll(bool incoming)
{
    trim_preroll(MIC_AUDIO_PREROLL_FRAMES - (incoming ? 1u : 0u));
}

void sv_mic_pcm_pool_discard_preroll(void)
{
    trim_preroll(0);
}

static slashvibe_mic_audio_frame_t *pool_take_free(void)
{
    slashvibe_mic_audio_frame_t *frame = NULL;
    if (uxQueueMessagesWaiting(s_ready_queue) >= MIC_AUDIO_PREROLL_FRAMES)
        sv_mic_pcm_prepare_idle_capture();
    if (xQueueReceive(s_free_queue, &frame, 0) == pdPASS) return frame;
    if (xQueueReceive(s_ready_queue, &frame, 0) == pdPASS) {
        if (sv_mic_pcm_owner() == SV_MIC_PCM_NONE) {
            increment_stat(&s_stats.audio_preroll_evictions);
        } else {
            increment_stat(&s_stats.audio_ready_overflows);
        }
        return frame;
    }
    increment_stat(&s_stats.audio_pool_exhaustions);
    return NULL;
}

static void pool_publish(slashvibe_mic_audio_frame_t *frame)
{
    if (xQueueSend(s_ready_queue, &frame, 0) == pdPASS) return;

    slashvibe_mic_audio_frame_t *oldest = NULL;
    if (xQueueReceive(s_ready_queue, &oldest, 0) == pdPASS) {
        if (sv_mic_pcm_owner() == SV_MIC_PCM_NONE) {
            increment_stat(&s_stats.audio_preroll_evictions);
        } else {
            increment_stat(&s_stats.audio_ready_overflows);
        }
        if (xQueueSend(s_ready_queue, &frame, 0) == pdPASS) {
            (void)xQueueSend(s_free_queue, &oldest, 0);
            return;
        }
        (void)xQueueSend(s_free_queue, &oldest, 0);
    }
    (void)xQueueSend(s_free_queue, &frame, 0);
}

bool sv_mic_pcm_pool_ready(void)
{
    return atomic_load_explicit(&s_ready, memory_order_acquire) &&
           atomic_load_explicit(&s_audio_ready, memory_order_acquire);
}

bool slashvibe_mic_control_audio_frame_is_current(
    const slashvibe_mic_audio_frame_t *frame)
{
    return frame != NULL &&
           atomic_load_explicit(&s_ready, memory_order_acquire) &&
           frame->connection_epoch ==
               atomic_load_explicit(&s_connection_epoch, memory_order_relaxed) &&
           frame->route_revision == 1u &&
           frame->route_generation ==
               atomic_load_explicit(&s_audio_generation, memory_order_relaxed);
}

bool slashvibe_mic_control_audio_packet_begin(
    const slashvibe_mic_audio_binding_t *binding,
    uint32_t timeout_ms)
{
    if (binding == NULL || s_audio_lease == NULL ||
        xSemaphoreTake(s_audio_lease, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return false;
    }
    const bool current =
        atomic_load_explicit(&s_ready, memory_order_acquire) &&
        slashvibe_mic_audio_binding_matches(
            binding,
            atomic_load_explicit(&s_connection_epoch, memory_order_relaxed),
            1u,
            atomic_load_explicit(&s_audio_generation, memory_order_relaxed));
    if (!current) xSemaphoreGive(s_audio_lease);
    return current;
}

void slashvibe_mic_control_audio_packet_end(void)
{
    if (s_audio_lease != NULL) xSemaphoreGive(s_audio_lease);
}

slashvibe_mic_audio_frame_t *sv_mic_pcm_pool_take(uint32_t timeout_ms)
{
    slashvibe_mic_audio_frame_t *frame = NULL;
    if (!atomic_load_explicit(&s_ready, memory_order_acquire) ||
        s_ready_queue == NULL ||
        xQueueReceive(s_ready_queue, &frame, (TickType_t)(((uint64_t)timeout_ms * configTICK_RATE_HZ) / 1000U)) != pdPASS) {
        return NULL;
    }
    if (slashvibe_mic_control_audio_frame_is_current(frame)) return frame;
    if(!sv_mic_pcm_pool_return(frame)) ESP_LOGE(TAG, "PCM free queue rejected a pool frame");
    return NULL;
}

bool sv_mic_pcm_pool_return(slashvibe_mic_audio_frame_t *frame)
{
    return frame && s_free_queue && xQueueSend(s_free_queue, &frame, 0) == pdPASS;
}

void slashvibe_mic_control_note_uac_underflow(void)
{
    increment_stat(&s_stats.uac_underflows);
}

void slashvibe_mic_control_note_uac_zero_samples(size_t samples)
{
    portENTER_CRITICAL(&s_stats_lock);
    s_stats.uac_zero_samples += (uint32_t)samples;
    portEXIT_CRITICAL(&s_stats_lock);
}

void slashvibe_mic_control_note_uac_discontinuity(void)
{
    increment_stat(&s_stats.uac_discontinuities);
}

size_t slashvibe_mic_control_audio_buffered_samples(void)
{
    if (s_ready_queue == NULL) return 0u;
    return (size_t)uxQueueMessagesWaiting(s_ready_queue) *
           SLASHVIBE_MIC_AUDIO_MONO_SAMPLES;
}

void slashvibe_mic_control_set_input_sink(sv_mic_input_sink_t sink)
{
    atomic_store(&s_input_sink, sink);
}

bool slashvibe_mic_control_epoch_is_current(uint32_t connection_epoch)
{
    return connection_epoch != 0u &&
           atomic_load_explicit(&s_ready, memory_order_acquire) &&
           connection_epoch ==
               atomic_load_explicit(&s_connection_epoch, memory_order_relaxed);
}

bool slashvibe_mic_control_event_is_current(
    const sv_input_event_t *event)
{
    return event != NULL &&
           slashvibe_mic_control_epoch_is_current(event->connection_epoch);
}

static void observe_input(const sv_input_physical_state_t *sample,
                          const sv_input_event_t *edges, unsigned count)
{
    sv_mic_input_sink_t sink = atomic_load(&s_input_sink);
    if(!sink) return;
    esp_err_t result = sink(sample, edges, count);
    if(result != ESP_OK) increment_stat(result == ESP_ERR_INVALID_STATE ?
        &s_stats.control_event_suppressed : &s_stats.control_event_overflows);
}

static void invalidate_input_source(void)
{
    if(!atomic_exchange(&s_input_source_replaced, false)) return;
    slashvibe_mic_input_state_init(&s_input_state);
    const sv_input_physical_state_t lost = {.kind = SV_INPUT_SOURCE_LOST,
        .epoch = atomic_load(&s_connection_epoch), .time_ms = now_ms()};
    observe_input(&lost, NULL, 0);
}

static void note_rx_sequence(uint8_t channel, uint16_t sequence)
{
    if (channel >= sizeof(s_rx_sequence) / sizeof(s_rx_sequence[0])) return;
    if (s_rx_sequence_valid[channel]) {
        const uint16_t expected =
            slashvibe_mic_uart_sequence_next(s_rx_sequence[channel]);
        if (sequence != expected) increment_stat(&s_stats.sequence_gaps);
    } else {
        s_rx_sequence_valid[channel] = true;
    }
    s_rx_sequence[channel] = sequence;
}

static void dispatch_uart_frame(const slashvibe_mic_uart_frame_t *frame,
                                void *context)
{
    (void)context;
    increment_stat(&s_stats.uart_rx_records);
    if (frame->channel != SLASHVIBE_MIC_UART_CHANNEL_OTA)
        note_rx_sequence(frame->channel, frame->sequence);
    portENTER_CRITICAL(&s_stats_lock);
    s_stats.last_uart_activity_ms = now_ms();
    portEXIT_CRITICAL(&s_stats_lock);

#if MIC_TX_CONTROL_ENABLED
    if (frame->channel == SLASHVIBE_MIC_UART_CHANNEL_IMU ||
        frame->channel == SLASHVIBE_MIC_UART_CHANNEL_HAPTIC ||
        (frame->channel == SLASHVIBE_MIC_UART_CHANNEL_CONTROL && frame->payload_length == 4 &&
         (frame->payload[0] == 0x1f || frame->payload[0] == SV_AC710_AUX_GET_CURSOR ||
          frame->payload[0] == SV_AC710_AUX_LED_GET || frame->payload[0] == SV_AC710_AUX_LED_SET))) {
        portENTER_CRITICAL(&s_stats_lock);
        sv_mic_tx_link_receive(&s_tx_link, frame->channel, frame->payload, frame->payload_length,
                               (uint64_t)esp_timer_get_time() / 1000u);
        portEXIT_CRITICAL(&s_stats_lock);
        return;
    }
#endif
    if (frame->channel == SLASHVIBE_MIC_UART_CHANNEL_CONTROL) {
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT && !MIC_TX_CONTROL_ENABLED
        if (frame->payload_length == 4u && frame->payload[0] >= 0x28 && frame->payload[0] <= 0x38) {
            portENTER_CRITICAL(&s_stats_lock);
            if (frame->payload[0] <= 0x2f) {
                if (atomic_load(&s_exchange_claimed))
                    slashvibe_mic_remote_reply_feed(&s_remote_reply, frame->payload, frame->payload_length);
            } else if (!s_remote_stream_blocked) {
                sv_mic_telemetry_accept_hall(atomic_load(&s_connection_epoch), &s_remote_sample,
                                             frame->payload, frame->payload_length, now_ms());
            }
            portEXIT_CRITICAL(&s_stats_lock);
            return;
        }
        if (frame->payload_length == 4u &&
            (frame->payload[0] == 0x15 || frame->payload[0] == 0x16)) {
            portENTER_CRITICAL(&s_stats_lock);
            if (atomic_load(&s_exchange_claimed))
                slashvibe_mic_hall_reply_feed(&s_hall_reply, frame->payload, frame->payload_length);
            portEXIT_CRITICAL(&s_stats_lock);
            return; /* Hall replies never enter the button/joystick event path. */
        }
#endif
        slashvibe_mic_control_packet_t packet;
        if (slashvibe_mic_control_packet_decode(
                frame->payload, frame->payload_length, &packet) !=
            SLASHVIBE_MIC_CONTROL_PACKET_OK) {
            increment_stat(&s_stats.control_payload_errors);
            return;
        }
        if (packet.type == SLASHVIBE_MIC_PACKET_STATUS) {
            increment_stat(&s_stats.status_records);
            return;
        }
        invalidate_input_source();
        sv_input_event_t edges[5];
        sv_input_physical_state_t sample;
        unsigned count;
        if(slashvibe_mic_input_state_update(&s_input_state, &packet, atomic_load(&s_connection_epoch),
                                            now_ms(), &sample, edges, &count))
            observe_input(&sample, edges, count);
        return;
    }

#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    if (frame->channel == SLASHVIBE_MIC_UART_CHANNEL_OTA) {
        if (!slashvibe_mic_ota_active()) return;
        slashvibe_mic_ota_record_t record = {.sequence = frame->sequence};
        if (frame->payload_length != sizeof(record.payload) || frame->payload[0] != 0x80) {
            atomic_store(&s_ota_fault, true);
            increment_stat(&s_stats.unsupported_messages);
            return;
        }
        memcpy(record.payload, frame->payload, sizeof(record.payload));
        if (xQueueSend(s_ota_queue, &record, 0) != pdPASS) {
            atomic_store(&s_ota_fault, true);
            increment_stat(&s_stats.ota_queue_overflows);
        }
        return;
    }
    if (frame->channel == SLASHVIBE_MIC_UART_CHANNEL_POWER) {
        portENTER_CRITICAL(&s_stats_lock);
#if MIC_TX_CONTROL_ENABLED
        slashvibe_ac710_power_t power;
        if (slashvibe_ac710_power_decode_v7(frame->payload, frame->payload_length, &power)) {
            sv_mic_telemetry_power(atomic_load(&s_connection_epoch), &power);
            sv_mic_tx_link_power(&s_tx_link, &power);
#else
        if(sv_mic_telemetry_accept_power(atomic_load(&s_connection_epoch), frame->payload,
                                         frame->payload_length)) {
#endif
            ++s_stats.power_rx_records;
        } else {
            ++s_stats.power_payload_errors;
        }
        portEXIT_CRITICAL(&s_stats_lock);
        return;
    }
    if (frame->channel == SLASHVIBE_MIC_UART_CHANNEL_PAIR) {
        increment_stat(&s_stats.pair_rx_records);
        if (frame->payload_length != 8u ||
            xQueueSend(s_pair_queue, frame->payload, 0) != pdPASS) {
            increment_stat(&s_stats.pair_queue_overflows);
        }
        return;
    }
#endif
    increment_stat(&s_stats.unsupported_messages);
}

/* Only the UART owner touches the streaming decoder. Publish its error counts
 * with the partial-record length before the next read. Caller holds s_stats_lock. */
static void publish_uart_counters(void)
{
    s_stats.uart_frame_errors =
        s_uart_protocol.counters.cobs_errors +
        s_uart_protocol.counters.oversize_records +
        s_uart_protocol.counters.short_records +
        s_uart_protocol.counters.version_errors +
        s_uart_protocol.counters.channel_errors +
        s_uart_protocol.counters.sequence_errors +
        s_uart_protocol.counters.length_errors +
        s_uart_protocol.counters.crc_errors;
    s_stats.uart_protocol_errors = s_uart_protocol.counters;
}

static void uart_task(void *argument)
{
    (void)argument;
    uint8_t bytes[MIC_UART_READ_BYTES];
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    uint32_t last_power_query_ms = now_ms() - MIC_POWER_QUERY_INTERVAL_MS;
#if !MIC_TX_CONTROL_ENABLED
    uint8_t power_sequence = 0u;
#endif
#endif
    for (;;) {
        invalidate_input_source();
#if MIC_TX_CONTROL_ENABLED
        int64_t started = esp_timer_get_time();
#endif
        const int length = bsp_mic_rx_uart_read(bytes, sizeof(bytes), MIC_UART_READ_TIMEOUT_MS);
        if (length > 0) {
            portENTER_CRITICAL(&s_stats_lock);
            s_stats.uart_rx_bytes += (uint32_t)length;
#if MIC_TX_CONTROL_ENABLED
            uint32_t before = s_tx_link.sample.received;
            uint32_t source = atomic_load(&s_tx_source);
            uint32_t elapsed = (uint32_t)(esp_timer_get_time() - started);
#endif
            portEXIT_CRITICAL(&s_stats_lock);
            slashvibe_mic_uart_protocol_feed(&s_uart_protocol, bytes,
                                             (size_t)length,
                                             dispatch_uart_frame, NULL);
            portENTER_CRITICAL(&s_stats_lock);
            publish_uart_counters();
#if MIC_TX_CONTROL_ENABLED
            sv_mic_imu_snapshot_t *imu = &s_tx_link.sample;
            uint32_t count = imu->received - before;
            if (source == atomic_load(&s_tx_source) && count) {
                imu->uart_single += count == 1;
                imu->uart_double += count == 2;
                imu->uart_burst += count >= 3;
                if ((uint32_t)length > imu->uart_max_bytes) {
                    imu->uart_max_bytes = (uint32_t)length;
                }
                if (elapsed > imu->uart_max_us) {
                    imu->uart_max_us = elapsed;
                }
            }
#endif
            s_stats.uart_partial_record_bytes = (uint32_t)
                slashvibe_mic_uart_protocol_partial_bytes(&s_uart_protocol);
            portEXIT_CRITICAL(&s_stats_lock);
        } else if (length < 0) {
            increment_stat(&s_stats.uart_read_errors);
            if (slashvibe_mic_ota_active()) atomic_store(&s_ota_fault, true);
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
            portENTER_CRITICAL(&s_stats_lock);
#if MIC_TX_CONTROL_ENABLED
            reset_tx_link();
#else
            if (atomic_load(&s_exchange_claimed)) { s_hall_reply.invalid = true; s_remote_reply.invalid = true; }
            memset(&s_remote_sample, 0, sizeof(s_remote_sample));
#endif
            sv_mic_telemetry_mark_stale(atomic_load(&s_connection_epoch), true, true);
            portEXIT_CRITICAL(&s_stats_lock);
#endif
        }
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
        const uint32_t current_ms = now_ms();
        if (!slashvibe_mic_ota_active() && !slashvibe_mic_control_exchange_active() &&
            atomic_load_explicit(&s_ready, memory_order_acquire) &&
            (uint32_t)(current_ms - last_power_query_ms) >= MIC_POWER_QUERY_INTERVAL_MS) {
            uint8_t query[4];
#if MIC_TX_CONTROL_ENABLED
            portENTER_CRITICAL(&s_stats_lock);
            bool ready = sv_mic_tx_link_background_query(&s_tx_link, query);
            portEXIT_CRITICAL(&s_stats_lock);
            if (!ready) continue;
#else
            slashvibe_ac710_power_query(++power_sequence, query);
#endif
            if (uart_send(SLASHVIBE_MIC_UART_CHANNEL_POWER, query, sizeof(query)) != ESP_OK) {
                increment_stat(&s_stats.power_query_errors);
            }
            last_power_query_ms = current_ms;
        }
#endif
    }
}



bool slashvibe_mic_control_pair_take(uint8_t payload[8], uint32_t timeout_ms)
{
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    return payload != NULL && s_pair_queue != NULL &&
           xQueueReceive(s_pair_queue, payload, pdMS_TO_TICKS(timeout_ms)) == pdPASS;
#else
    (void)payload;
    (void)timeout_ms;
    return false;
#endif
}

esp_err_t slashvibe_mic_control_pair_send(const uint8_t payload[8])
{
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    return uart_send(SLASHVIBE_MIC_UART_CHANNEL_PAIR, payload, 8u);
#else
    (void)payload;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

static bool exchange_is_current(const slashvibe_mic_exchange_context_t *exchange)
{
#if MIC_TX_CONTROL_ENABLED
    /* A UART read error or source change clears in-flight requests. Check again
     * after acquiring the lock and before each FIFO write so a polled action
     * cannot carry over to the next connection. */
    if (exchange && atomic_load(&s_exchange_claimed)) {
        portENTER_CRITICAL(&s_stats_lock);
        bool active = s_tx_link.channel != 0;
        portEXIT_CRITICAL(&s_stats_lock);
        if (!active) {
            return false;
        }
    }
#endif
    return !exchange || !exchange->is_current || exchange->is_current(exchange->connection_generation);
}

static uint32_t tx_now(void *context) { (void)context; return now_ms(); }
static int tx_fifo(const uint8_t *bytes, size_t length, void *context)
{
    const slashvibe_mic_exchange_context_t *tx = context;
    if (!exchange_is_current(tx) || !slashvibe_mic_uart_remaining_ms(now_ms(), tx->deadline_ms)) return -1;
    return bsp_mic_rx_uart_write_fifo(bytes, length);
}
static bool tx_drain(uint32_t timeout_ms, void *context)
{
    const slashvibe_mic_exchange_context_t *tx = context;
    if (!exchange_is_current(tx)) return false;
    const uint32_t remaining = slashvibe_mic_uart_remaining_ms(now_ms(), tx->deadline_ms);
    if (!remaining) return false;
    if (remaining < timeout_ms) timeout_ms = remaining;
    return bsp_mic_rx_uart_drain(timeout_ms) == ESP_OK;
}

static uint32_t limit_deadline(uint32_t deadline_ms, uint32_t max_wait_ms)
{
    const uint32_t now = now_ms();
    return slashvibe_mic_uart_remaining_ms(now, deadline_ms) > max_wait_ms
        ? now + max_wait_ms : deadline_ms;
}

bool slashvibe_mic_ota_active(void)
{
    return atomic_load(&s_ota_claimed) &&
        (uint32_t)(now_ms() - atomic_load(&s_ota_touch_ms)) < MIC_OTA_LEASE_MS;
}

bool slashvibe_mic_ota_claim(void)
{
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    if (!atomic_load(&s_ready) || !s_uart_tx_mutex ||
        xSemaphoreTake(s_uart_tx_mutex, pdMS_TO_TICKS(MIC_UART_TX_TIMEOUT_MS)) != pdTRUE)
        return false;
    const bool available = !slashvibe_mic_ota_active() && !slashvibe_mic_control_exchange_active();
    if (available) {
        xQueueReset(s_ota_queue);
        atomic_store(&s_ota_fault, false);
        atomic_store(&s_ota_touch_ms, now_ms());
        atomic_store(&s_ota_claimed, true);
    }
    xSemaphoreGive(s_uart_tx_mutex);
    return available;
#else
    return false;
#endif
}

void slashvibe_mic_ota_release(void) { atomic_store(&s_ota_claimed, false); }

esp_err_t slashvibe_mic_ota_take(slashvibe_mic_ota_record_t *record, uint32_t timeout_ms)
{
    if (!record || !s_ota_queue || !slashvibe_mic_ota_active()) return ESP_ERR_INVALID_STATE;
    if (atomic_load(&s_ota_fault)) return ESP_FAIL;
    const BaseType_t result = xQueueReceive(s_ota_queue, record, pdMS_TO_TICKS(timeout_ms));
    if (atomic_load(&s_ota_fault)) return ESP_FAIL;
    return result == pdPASS ? ESP_OK : ESP_ERR_TIMEOUT;
}

static esp_err_t take_uart_mutex(const slashvibe_mic_exchange_context_t *exchange)
{
    if (!atomic_load(&s_ready) || !s_uart_tx_mutex || !exchange_is_current(exchange)) return ESP_ERR_INVALID_STATE;
    uint32_t wait_ms = MIC_UART_TX_TIMEOUT_MS;
    if (exchange) {
        const uint32_t remaining = slashvibe_mic_uart_remaining_ms(now_ms(), exchange->deadline_ms);
        if (!remaining) return ESP_ERR_TIMEOUT;
        if (remaining < wait_ms) wait_ms = remaining;
    }
    const bool acquired = xSemaphoreTake(s_uart_tx_mutex, pdMS_TO_TICKS(wait_ms)) == pdTRUE;
    if (exchange && !slashvibe_mic_uart_remaining_ms(now_ms(), exchange->deadline_ms)) {
        if (acquired) xSemaphoreGive(s_uart_tx_mutex);
        return ESP_ERR_TIMEOUT;
    }
    if (acquired && !exchange_is_current(exchange)) {
        xSemaphoreGive(s_uart_tx_mutex);
        return ESP_ERR_INVALID_STATE;
    }
    return acquired ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t uart_send_sequence(uint8_t channel, uint16_t requested_sequence,
    const uint8_t *payload, uint16_t payload_length, const slashvibe_mic_exchange_context_t *exchange)
{
    if ((payload == NULL && payload_length != 0u) ||
        payload_length > SLASHVIBE_MIC_UART_MAX_PAYLOAD ||
        channel >= sizeof(s_tx_sequence) / sizeof(s_tx_sequence[0])) return ESP_ERR_INVALID_ARG;
    const esp_err_t lock_result = take_uart_mutex(exchange);
    if (lock_result != ESP_OK) return lock_result;
    const bool ota = channel == SLASHVIBE_MIC_UART_CHANNEL_OTA;
    /* Only the owner of the remote slot passes a deadline. Polling, pairing and OTA never do. */
    if (ota != slashvibe_mic_ota_active() ||
        (exchange != NULL) != slashvibe_mic_control_exchange_active()) {
        xSemaphoreGive(s_uart_tx_mutex);
        return ESP_ERR_INVALID_STATE;
    }
    if (ota) {
        atomic_store(&s_ota_touch_ms, now_ms());
#if MIC_TX_CONTROL_ENABLED
        if (payload_length) {
            portENTER_CRITICAL(&s_stats_lock);
            sv_mic_tx_link_note_ota(&s_tx_link, payload[0]);
            if (payload[0] == 1u) {
                atomic_fetch_add(&s_tx_source, 1);
            }
            portEXIT_CRITICAL(&s_stats_lock);
        }
#endif
    }
    const uint16_t sequence = requested_sequence ? requested_sequence :
        slashvibe_mic_uart_sequence_next(s_tx_sequence[channel]);
    uint8_t wire[SLASHVIBE_MIC_UART_MAX_WIRE_RECORD];
    size_t wire_length = 0u;
    esp_err_t result = ESP_FAIL;
#if MIC_TX_CONTROL_ENABLED
    if (slashvibe_mic_uart_encode_v7_frame(channel, sequence, payload,
#elif CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    if (slashvibe_mic_uart_encode_ac710_frame(channel, sequence, payload,
#else
    if (slashvibe_mic_uart_encode_frame(channel, sequence, payload,
#endif
            payload_length, wire, sizeof(wire), &wire_length)) {
        slashvibe_mic_exchange_context_t tx = { .deadline_ms = now_ms() + MIC_UART_TX_TIMEOUT_MS };
        if (exchange) {
            tx = *exchange;
            tx.deadline_ms = limit_deadline(exchange->deadline_ms, MIC_UART_TX_TIMEOUT_MS);
        }
        const slashvibe_mic_uart_tx_io_t io = {tx_now, tx_fifo, tx_drain, &tx};
        const bool sent = slashvibe_mic_uart_write_record_until(&io, wire, wire_length,
            tx.deadline_ms, &s_tx_needs_delimiter);
        if (!sent && !exchange_is_current(exchange)) result = ESP_ERR_INVALID_STATE;
        else if (!sent && exchange && !slashvibe_mic_uart_remaining_ms(now_ms(), exchange->deadline_ms))
            result = ESP_ERR_TIMEOUT;
        if (sent) {
            s_tx_sequence[channel] = sequence;
            increment_stat(&s_stats.uart_tx_records);
            result = ESP_OK;
        }
    }
    if (result != ESP_OK) increment_stat(&s_stats.uart_tx_errors);
    xSemaphoreGive(s_uart_tx_mutex);
    return result;
}

static esp_err_t uart_send(uint8_t channel, const uint8_t *payload, uint16_t length)
{ return uart_send_sequence(channel, 0, payload, length, NULL); }

esp_err_t slashvibe_mic_ota_send(uint16_t sequence, const uint8_t *payload, uint16_t length)
{
    if (!sequence || !payload || !length || length > 197u) return ESP_ERR_INVALID_ARG;
    return uart_send_sequence(SLASHVIBE_MIC_UART_CHANNEL_OTA, sequence, payload, length, NULL);
}

bool slashvibe_mic_control_exchange_active(void) { return atomic_load(&s_exchange_claimed); }

#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
static esp_err_t claim_exchange(const slashvibe_mic_exchange_context_t *exchange)
{
    const esp_err_t result = take_uart_mutex(exchange);
    if (result != ESP_OK) return result;
    const bool available = !slashvibe_mic_ota_active() && !slashvibe_mic_control_exchange_active();
    if (available) atomic_store(&s_exchange_claimed, true);
    xSemaphoreGive(s_uart_tx_mutex);
    return available ? ESP_OK : ESP_ERR_INVALID_STATE;
}

#endif

uint32_t sv_mic_tx_source_generation(void)
{
#if MIC_TX_CONTROL_ENABLED
    return atomic_load(&s_tx_source);
#else
    return 0;
#endif
}

#if MIC_TX_CONTROL_ENABLED
static esp_err_t exchange_tx(uint8_t action, uint8_t arg, const sv_ac710_haptic_custom_t *custom,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    if (issued) {
        *issued = false;
    }
    if (!exchange || !reply || !issued ||
        (action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM && !sv_ac710_haptic_custom_valid(custom))) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t result = claim_exchange(exchange);
    if (result != ESP_OK) return result;
    portENTER_CRITICAL(&s_stats_lock);
    const bool started = custom ?
        sv_mic_tx_link_begin_custom(&s_tx_link, custom, exchange->connection_generation) :
        sv_mic_tx_link_begin(&s_tx_link, action, arg, exchange->connection_generation);
    const uint8_t channel = s_tx_link.channel;
    portEXIT_CRITICAL(&s_stats_lock);

    if (!started) {
        result = ESP_ERR_INVALID_ARG;
    }
    while (result == ESP_OK) {
        if (!exchange_is_current(exchange) || !atomic_load(&s_ready)) {
            result = ESP_ERR_INVALID_STATE;
            break;
        }
        uint8_t payload[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE];
        uint16_t payload_length;
        const uint32_t now = now_ms();
        if (!slashvibe_mic_uart_remaining_ms(now, exchange->deadline_ms)) {
            result = ESP_ERR_TIMEOUT;
            break;
        }
        portENTER_CRITICAL(&s_stats_lock);
        const bool done = s_tx_link.done;
        if (done) {
            *reply = s_tx_link.reply;
        }
        const sv_ac710_aux_step_t step = sv_mic_tx_link_poll_request(&s_tx_link, now, payload,
                                                                     &payload_length);
        portEXIT_CRITICAL(&s_stats_lock);
        if (done) {
            break;
        }
        if (step == SV_AC710_AUX_IDLE) {
            result = ESP_ERR_INVALID_STATE; /* UART error or peer replaced. */
        } else if (step == SV_AC710_AUX_TIMEOUT) {
            result = ESP_ERR_TIMEOUT;
        } else if (step == SV_AC710_AUX_SEND) {
            if (payload[0] != SV_AC710_AUX_GET_CURSOR) {
                *issued = true;
            }
            result = uart_send_sequence(channel, 0, payload, payload_length, exchange);
        } else {
            vTaskDelay(1);
        }
    }
    portENTER_CRITICAL(&s_stats_lock);
    sv_mic_tx_link_end(&s_tx_link);
    atomic_store(&s_exchange_claimed, false);
    portEXIT_CRITICAL(&s_stats_lock);
    return result;
}

esp_err_t sv_mic_tx_exchange(uint8_t action, uint8_t arg,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    return exchange_tx(action, arg, NULL, exchange, reply, issued);
}

esp_err_t sv_mic_tx_play_custom(const sv_ac710_haptic_custom_t *custom,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    return exchange_tx(SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, custom, exchange, reply, issued);
}

esp_err_t sv_mic_imu_read(sv_mic_imu_snapshot_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    if (!atomic_load(&s_ready)) return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&s_stats_lock);
    *out = sv_mic_imu_snapshot(&s_tx_link, (uint64_t)esp_timer_get_time() / 1000u);
    out->stamp.epoch = atomic_load(&s_connection_epoch);
    out->source = atomic_load(&s_tx_source);
    portEXIT_CRITICAL(&s_stats_lock);
    return ESP_OK;
}
#else
esp_err_t sv_mic_tx_play_custom(const sv_ac710_haptic_custom_t *custom,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    (void)custom;
    return sv_mic_tx_exchange(SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, exchange, reply, issued);
}

esp_err_t sv_mic_tx_exchange(uint8_t action, uint8_t arg,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    (void)action; (void)arg; (void)exchange; (void)reply;
    if (issued) *issued = false;
    return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t sv_mic_imu_read(sv_mic_imu_snapshot_t *out)
{
    (void)out;
    return ESP_ERR_NOT_SUPPORTED;
}
#endif

#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT && !MIC_TX_CONTROL_ENABLED
/* All sends, waits and retry windows end at the caller's absolute deadline. */
static esp_err_t exchange_packets(const uint8_t payload[4], const slashvibe_mic_exchange_context_t *exchange,
    uint32_t epoch, unsigned attempts, uint32_t retry_ms, uint32_t max_wait_ms,
    esp_err_t (*read_reply)(void *), void *snapshot)
{
    slashvibe_mic_exchange_context_t phase = *exchange;
    phase.deadline_ms = limit_deadline(exchange->deadline_ms, max_wait_ms);
    while (attempts) {
        if (!slashvibe_mic_uart_remaining_ms(now_ms(), phase.deadline_ms)) return ESP_ERR_TIMEOUT;
        if (!exchange_is_current(exchange) || !atomic_load(&s_ready) || atomic_load(&s_connection_epoch) != epoch)
            return ESP_ERR_INVALID_STATE;
        const uint32_t wait_until = --attempts ? limit_deadline(phase.deadline_ms, retry_ms) : phase.deadline_ms;
        const esp_err_t sent = uart_send_sequence(SLASHVIBE_MIC_UART_CHANNEL_CONTROL, 0,
            payload, 4, &phase);
        if (sent != ESP_OK) return sent; /* A partial write has an uncertain outcome. */
        for (;;) {
            if (!slashvibe_mic_uart_remaining_ms(now_ms(), phase.deadline_ms)) return ESP_ERR_TIMEOUT;
            if (!exchange_is_current(exchange) || !atomic_load(&s_ready) || atomic_load(&s_connection_epoch) != epoch)
                return ESP_ERR_INVALID_STATE;
            portENTER_CRITICAL(&s_stats_lock);
            const esp_err_t result = read_reply(snapshot);
            portEXIT_CRITICAL(&s_stats_lock);
            if (result != ESP_ERR_TIMEOUT) return result;
            const uint32_t remaining = slashvibe_mic_uart_remaining_ms(now_ms(), wait_until);
            if (!remaining) break;
            TickType_t ticks = pdMS_TO_TICKS(remaining < 10u ? remaining : 10u);
            if (!ticks) {
                /* A sub-tick retry window can end before the absolute deadline.
                 * Wake on the next tick if the transaction still has one to spend. */
                if (!pdMS_TO_TICKS(slashvibe_mic_uart_remaining_ms(now_ms(), phase.deadline_ms)))
                    return ESP_ERR_TIMEOUT;
                ticks = 1;
            }
            vTaskDelay(ticks);
        }
    }
    return ESP_ERR_TIMEOUT;
}

static esp_err_t hall_reply(void *snapshot)
{
    if (s_hall_reply.invalid) return ESP_FAIL;
    return slashvibe_mic_hall_reply_snapshot(&s_hall_reply, snapshot) ? ESP_OK : ESP_ERR_TIMEOUT;
}
#endif

esp_err_t slashvibe_mic_control_hall_exchange(uint8_t operation,
    const slashvibe_mic_exchange_context_t *exchange, slashvibe_mic_hall_snapshot_t *snapshot)
{
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT && !MIC_TX_CONTROL_ENABLED
    if (!exchange || !snapshot || operation > SLASHVIBE_MIC_HALL_CANCEL) return ESP_ERR_INVALID_ARG;
    const uint32_t epoch = atomic_load(&s_connection_epoch);
    esp_err_t result = claim_exchange(exchange);
    if (result != ESP_OK) return result;
    if (!s_hall_transaction) s_hall_transaction = (uint16_t)esp_random();
    if (++s_hall_transaction == 0) ++s_hall_transaction;
    uint8_t payload[4];
    slashvibe_mic_hall_request(s_hall_transaction, operation, payload);
    portENTER_CRITICAL(&s_stats_lock);
    slashvibe_mic_hall_reply_init(&s_hall_reply, s_hall_transaction);
    portEXIT_CRITICAL(&s_stats_lock);
    const unsigned attempts = operation == SLASHVIBE_MIC_HALL_CANCEL ? 3 : 1;
    const uint32_t max_wait_ms = operation == SLASHVIBE_MIC_HALL_QUERY ? 1000u : 2250u;
    result = exchange_packets(payload, exchange, epoch, attempts, 750u, max_wait_ms, hall_reply, snapshot);
    atomic_store(&s_exchange_claimed, false);
    return result;
#else
    (void)operation; (void)exchange; (void)snapshot;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

/* The same claim serializes legacy cancel and every v2 origin. */
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT && !MIC_TX_CONTROL_ENABLED
static esp_err_t remote_reply(void *snapshot)
{
    if (s_remote_reply.invalid) return ESP_ERR_INVALID_RESPONSE;
    return slashvibe_mic_remote_reply_snapshot(&s_remote_reply, snapshot) ? ESP_OK : ESP_ERR_TIMEOUT;
}

static esp_err_t remote_exchange_claimed(uint8_t operation, uint16_t value,
    const slashvibe_mic_exchange_context_t *exchange, uint32_t epoch, slashvibe_mic_remote_snapshot_t *snapshot)
{
    if (!s_remote_token) s_remote_token = (uint8_t)esp_random();
    if (++s_remote_token == 0) ++s_remote_token;
    uint8_t payload[4];
    if (!slashvibe_mic_remote_request(s_remote_token, operation, value, payload)) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_stats_lock);
    slashvibe_mic_remote_reply_init(&s_remote_reply, s_remote_token, operation);
    portEXIT_CRITICAL(&s_stats_lock);
    const bool query = operation == SLASHVIBE_REMOTE_QUERY;
    const unsigned attempts = query || operation == SLASHVIBE_REMOTE_START ? 1 : 14;
    return exchange_packets(payload, exchange, epoch, attempts, 150u,
        query ? 1000u : 2000u, remote_reply, snapshot);
}
#endif
esp_err_t slashvibe_mic_control_remote_exchange(uint8_t operation, uint16_t value,
    const slashvibe_mic_exchange_context_t *exchange, slashvibe_mic_remote_snapshot_t *snapshot)
{
#if MIC_TX_CONTROL_ENABLED
    /* Legacy Mac QUERY and LED commands read the same switch. Keep the protocol
     * sentinel for disabled Hall fields. */
    if (operation != SLASHVIBE_REMOTE_QUERY && operation != SLASHVIBE_REMOTE_LED) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (!snapshot || value > 1 || (operation == SLASHVIBE_REMOTE_QUERY && value)) {
        return ESP_ERR_INVALID_ARG;
    }
    sv_mic_tx_reply_t reply;
    bool issued;
    esp_err_t result = sv_mic_tx_exchange(operation == SLASHVIBE_REMOTE_QUERY ?
        SV_AC710_AUX_LED_GET : SV_AC710_AUX_LED_SET, (uint8_t)value, exchange, &reply, &issued);
    if (result != ESP_OK) return result;
    if (reply.error == SV_AC710_AUX_UNSUPPORTED) return ESP_ERR_NOT_SUPPORTED;
    if (reply.error == SV_AC710_AUX_STALE) return ESP_ERR_INVALID_RESPONSE;
    *snapshot = (slashvibe_mic_remote_snapshot_t){
        .hall = {.transaction = reply.transaction, .result = reply.error == SV_AC710_AUX_BUSY ? 3 :
                 reply.error == SV_AC710_AUX_INVALID ? 2 : reply.error ? 7 : 0},
        .flags = reply.value == 0x11 ? 0x100 : 0,
        .normalized_mv = UINT16_MAX, .baseline_mv = UINT16_MAX, .range_mv = UINT16_MAX,
        .physical_mv = UINT16_MAX, .raw_adc = UINT16_MAX, .supply_mv = UINT16_MAX,
    };
    return ESP_OK;
#elif CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    const bool keep_range = operation == SLASHVIBE_REMOTE_START && value == SLASHVIBE_REMOTE_KEEP_RANGE;
    uint8_t check[4];
    if (!exchange || !snapshot || !slashvibe_mic_remote_request(1, operation, keep_range ? 0 : value, check))
        return ESP_ERR_INVALID_ARG;
    const uint32_t epoch = atomic_load(&s_connection_epoch);
    esp_err_t result = claim_exchange(exchange);
    if (result != ESP_OK) return result;
    /* Before a mutation, probe ownership after a P4-only restart. TX caches eight receipts.
     * An ordinary QUERY returns the first result, including explicit device errors. */
    for (unsigned collision = 0; collision < 9; ++collision) {
        result = remote_exchange_claimed(SLASHVIBE_REMOTE_QUERY, 0, exchange, epoch, snapshot);
        if (result != ESP_OK || operation == SLASHVIBE_REMOTE_QUERY || snapshot->hall.result != 2) break;
    }
    if (result == ESP_OK && operation != SLASHVIBE_REMOTE_QUERY) {
        if (snapshot->hall.result != 0 || (keep_range && (!snapshot->range_mv || snapshot->range_mv > 3290))) {
            result = ESP_FAIL;
        } else {
            if (keep_range) value = snapshot->range_mv;
            result = remote_exchange_claimed(operation, value, exchange, epoch, snapshot);
        }
    }
    portENTER_CRITICAL(&s_stats_lock);
    if (result == ESP_OK) {
        s_remote_stream_blocked = (snapshot->flags & 0x200) == 0;
        if (s_remote_stream_blocked) {
            memset(&s_remote_sample, 0, sizeof(s_remote_sample));
            sv_mic_telemetry_mark_stale(epoch, false, true);
        }
    } else {
        memset(&s_remote_sample, 0, sizeof(s_remote_sample));
        sv_mic_telemetry_mark_stale(epoch, false, true);
    }
    memset(&s_remote_reply, 0, sizeof(s_remote_reply));
    atomic_store(&s_exchange_claimed, false);
    portEXIT_CRITICAL(&s_stats_lock);
    return result;
#else
    (void)operation; (void)value; (void)exchange; (void)snapshot; return ESP_ERR_NOT_SUPPORTED;
#endif
}
esp_err_t slashvibe_mic_control_remote_sample(slashvibe_mic_remote_snapshot_t *snapshot, uint32_t *age_ms)
{
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT && !MIC_TX_CONTROL_ENABLED
    if (!snapshot || !age_ms) return ESP_ERR_INVALID_ARG;
    sv_mic_sample_t sample = sv_mic_telemetry_raw_hall(snapshot);
    *age_ms = sample.age_ms;
    return sample.freshness == SV_MIC_FRESH && atomic_load(&s_ready) ? ESP_OK : ESP_ERR_TIMEOUT;
#else
    (void)snapshot; (void)age_ms; return ESP_ERR_NOT_SUPPORTED;
#endif
}

void slashvibe_mic_control_tx_peer_rebound(uint32_t expected_rx_epoch)
{
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    portENTER_CRITICAL(&s_stats_lock);
    if(expected_rx_epoch && expected_rx_epoch == atomic_load(&s_connection_epoch)) {
        atomic_store(&s_input_source_replaced, true);
#if MIC_TX_CONTROL_ENABLED
        reset_tx_link();
#else
        memset(&s_remote_sample, 0, sizeof(s_remote_sample));
        s_remote_stream_blocked = false;
#endif
        sv_mic_telemetry_begin(expected_rx_epoch);
    }
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)expected_rx_epoch;
#endif
}

static void i2s_task(void *argument)
{
    (void)argument;
#if CONFIG_SLASHVIBE_MIC_I2S_48K_INPUT
    slashvibe_mic_audio_resampler_reset(&s_mic_i2s_resampler);
#endif
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    sv_mic_i2s_meter_t meter = {0};
#endif
    uint32_t frame_sequence = 0u;
    uint32_t previous_overflows = bsp_mic_rx_i2s_queue_overflows();
    uint32_t previous_epoch = 0u;
    uint32_t previous_generation = 0u;
    bool discontinuity = true;

    for (;;) {
        size_t bytes_read = 0u;
        const uint32_t before_read = bsp_mic_rx_i2s_queue_overflows();
        const esp_err_t result = bsp_mic_rx_i2s_read(s_mic_i2s_slot_words,
                                                  sizeof(s_mic_i2s_slot_words),
                                                  &bytes_read,
                                                  MIC_I2S_READ_TIMEOUT_MS);
        const uint32_t after_read = bsp_mic_rx_i2s_queue_overflows();
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
        const bool complete = result == ESP_OK && bytes_read == sizeof(s_mic_i2s_slot_words);
        sv_mic_i2s_snapshot_t snapshot;
        if (sv_mic_i2s_observe(&meter, complete ? s_mic_i2s_slot_words : NULL,
                               MIC_I2S_INPUT_SAMPLES, atomic_load(&s_audio_generation),
                               esp_timer_get_time(), &snapshot)) {
            portENTER_CRITICAL(&s_stats_lock);
            s_i2s_snapshot = snapshot;
            portEXIT_CRITICAL(&s_stats_lock);
        }
#endif
        if (result == ESP_ERR_TIMEOUT) {
            increment_stat(&s_stats.i2s_timeouts);
            discontinuity = true;
            continue;
        }
        if (result != ESP_OK || bytes_read != sizeof(s_mic_i2s_slot_words)) {
            portENTER_CRITICAL(&s_stats_lock);
            ++s_i2s_bus_errors;
            ++s_stats.i2s_read_errors;
            portEXIT_CRITICAL(&s_stats_lock);
            discontinuity = true;
            continue;
        }
        if (after_read != previous_overflows) {
            discontinuity = true;
        }
        previous_overflows = after_read;
        const slashvibe_mic_pcm_level_t left = slashvibe_mic_audio_measure(
            s_mic_i2s_slot_words, MIC_I2S_INPUT_SAMPLES, 2u);
        const slashvibe_mic_pcm_level_t right = slashvibe_mic_audio_measure(
            s_mic_i2s_slot_words + 1, MIC_I2S_INPUT_SAMPLES, 2u);
        portENTER_CRITICAL(&s_stats_lock);
        s_stats.i2s_frames++;
        s_stats.raw_slot_samples += MIC_I2S_INPUT_SAMPLES;
        s_stats.raw_left_nonzero += left.nonzero;
        s_stats.raw_right_nonzero += right.nonzero;
        if (left.peak > s_stats.raw_left_peak) s_stats.raw_left_peak = left.peak;
        if (right.peak > s_stats.raw_right_peak) s_stats.raw_right_peak = right.peak;
        portEXIT_CRITICAL(&s_stats_lock);
        slashvibe_mic_audio_frame_t *frame = pool_take_free();
        if (frame == NULL) {
            discontinuity = true;
            continue;
        }
        memset(frame, 0, sizeof(*frame));
        const uint32_t epoch = atomic_load_explicit(
            &s_connection_epoch, memory_order_relaxed);
        const uint32_t generation = atomic_load_explicit(
            &s_audio_generation, memory_order_relaxed);
        if (epoch != previous_epoch || generation != previous_generation) {
            discontinuity = true;
        }
        previous_epoch = epoch;
        previous_generation = generation;
#if CONFIG_SLASHVIBE_MIC_I2S_48K_INPUT
        if (discontinuity) slashvibe_mic_audio_resampler_reset(&s_mic_i2s_resampler);
        if (slashvibe_mic_audio_resample_left_slots(
                &s_mic_i2s_resampler, s_mic_i2s_slot_words,
                SLASHVIBE_MIC_AUDIO_I2S_WORDS, frame->samples,
#else
        if (slashvibe_mic_audio_extract_left_slots(
                s_mic_i2s_slot_words,
                sizeof(s_mic_i2s_slot_words) / sizeof(s_mic_i2s_slot_words[0]), frame->samples,
#endif
                SLASHVIBE_MIC_AUDIO_MONO_SAMPLES) !=
            SLASHVIBE_MIC_AUDIO_MONO_SAMPLES) {
            if(!sv_mic_pcm_pool_return(frame)) ESP_LOGE(TAG, "PCM free queue rejected a pool frame");
            increment_stat(&s_stats.i2s_read_errors);
            discontinuity = true;
            continue;
        }
        const slashvibe_mic_pcm_level_t pcm = slashvibe_mic_audio_measure(
            frame->samples, SLASHVIBE_MIC_AUDIO_MONO_SAMPLES, 1u);
        if (discontinuity) {
            memset(s_audio_level_window, 0, sizeof(s_audio_level_window));
            s_audio_level_sum = 0u;
            s_audio_level_next = 0u;
        }
        for (size_t i = 0u; i < SLASHVIBE_MIC_AUDIO_MONO_SAMPLES; ++i) {
            const int32_t old = s_audio_level_window[s_audio_level_next];
            const int32_t sample = frame->samples[i];
            s_audio_level_sum -= (uint64_t)(old * old);
            s_audio_level_sum += (uint64_t)(sample * sample);
            s_audio_level_window[s_audio_level_next] = (int16_t)sample;
            s_audio_level_next = (s_audio_level_next + 1u) % MIC_LEVEL_WINDOW_SAMPLES;
        }
        const uint32_t measured_ms = now_ms();
        portENTER_CRITICAL(&s_stats_lock);
        s_audio_level_snapshot = s_audio_level_sum;
        s_audio_level_ms = measured_ms;
        s_audio_level_epoch = epoch;
        s_audio_level_generation = generation;
        s_stats.pcm_samples += SLASHVIBE_MIC_AUDIO_MONO_SAMPLES;
        s_stats.pcm_nonzero += pcm.nonzero;
        if (pcm.peak > s_stats.pcm_peak) s_stats.pcm_peak = pcm.peak;
        portEXIT_CRITICAL(&s_stats_lock);
        frame_sequence++;
        if (frame_sequence == 0u) frame_sequence = 1u;
        frame->connection_epoch = epoch;
        frame->route_revision = 1u;
        frame->route_generation = generation;
        frame->frame_sequence = frame_sequence;
        frame->flags = discontinuity ? 1u : 0u;
        /* If the ISR evicted a buffer during read, the gap could be on
         * either side of this frame. Keep it isolated from both neighbors. */
        discontinuity = before_read != after_read;
        pool_publish(frame);
    }
}

esp_err_t slashvibe_mic_control_audio_prepare(void)
{
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    /* Reserve DMA before UI allocation. Start capture only with a reader. */
    return bsp_mic_rx_i2s_prepare(MIC_I2S_INPUT_RATE, MIC_I2S_INPUT_SAMPLES);
#else
    return bsp_mic_rx_i2s_init(MIC_I2S_INPUT_RATE, MIC_I2S_INPUT_SAMPLES);
#endif
}

static esp_err_t start_audio(void)
{
    if (atomic_flag_test_and_set(&s_audio_starting)) {
        return ESP_ERR_NOT_FINISHED;
    }
    esp_err_t result = ESP_OK;
    if (!atomic_load(&s_audio_ready)) {
        result = bsp_mic_rx_i2s_init(MIC_I2S_INPUT_RATE, MIC_I2S_INPUT_SAMPLES);
        if (result == ESP_OK) {
            s_i2s_task = xTaskCreateStatic(i2s_task, "mic_i2s", MIC_I2S_TASK_STACK_BYTES,
                                           NULL, MIC_TASK_PRIORITY, s_i2s_task_stack,
                                           &s_i2s_task_state);
            if (!s_i2s_task) {
                result = ESP_ERR_NO_MEM;
            }
        }
        if (result != ESP_OK) {
            const esp_err_t closed = bsp_mic_rx_i2s_close();
            if (closed != ESP_OK) {
                result = closed;
            }
        }
        portENTER_CRITICAL(&s_stats_lock);
        s_stats.audio_start_result = result;
        portEXIT_CRITICAL(&s_stats_lock);
        atomic_store_explicit(&s_audio_ready, result == ESP_OK, memory_order_release);
    }
    atomic_flag_clear(&s_audio_starting);
    return result;
}

esp_err_t slashvibe_mic_control_audio_start(void)
{
    if (!atomic_load_explicit(&s_ready, memory_order_acquire)) {
        return ESP_ERR_INVALID_STATE;
    }
    return start_audio();
}

static void cleanup_drivers(void)
{
    if (s_uart_task != NULL) {
        vTaskDelete(s_uart_task);
        s_uart_task = NULL;
    }
    (void)bsp_mic_rx_i2s_close();
    (void)bsp_mic_rx_uart_close();
}

esp_err_t slashvibe_mic_control_runtime_start(void)
{
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_started, &expected, true)) {
        return atomic_load(&s_ready) ? slashvibe_mic_control_audio_start() : ESP_ERR_NOT_FINISHED;
    }

    portENTER_CRITICAL(&s_stats_lock);
    memset(&s_stats, 0, sizeof(s_stats));
    s_i2s_bus_errors = 0;
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    s_i2s_snapshot = (sv_mic_i2s_snapshot_t){0};
#endif
    portEXIT_CRITICAL(&s_stats_lock);
    memset(s_rx_sequence, 0, sizeof(s_rx_sequence));
    memset(s_rx_sequence_valid, 0, sizeof(s_rx_sequence_valid));
    memset(s_tx_sequence, 0, sizeof(s_tx_sequence));
#if MIC_TX_CONTROL_ENABLED
    slashvibe_mic_uart_protocol_init_v7(&s_uart_protocol);
#elif CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    slashvibe_mic_uart_protocol_init_ac710(&s_uart_protocol);
#else
    slashvibe_mic_uart_protocol_init(&s_uart_protocol);
#endif
    slashvibe_mic_input_state_init(&s_input_state);
    atomic_store(&s_ready, false);
    atomic_store(&s_audio_ready, false);
    uint32_t epoch = esp_random();
    if (epoch == 0u) epoch = 1u;
    uint32_t generation = esp_random();
    if (generation == 0u) generation = 1u;
    portENTER_CRITICAL(&s_stats_lock);
#if MIC_TX_CONTROL_ENABLED
    reset_tx_link();
#elif CONFIG_SLASHVIBE_MIC_AC710_COMPAT
    memset(&s_remote_sample, 0, sizeof(s_remote_sample));
    s_remote_stream_blocked = false;
#endif
    sv_mic_telemetry_begin(epoch);
    atomic_store(&s_connection_epoch, epoch);
    portEXIT_CRITICAL(&s_stats_lock);
    atomic_store(&s_audio_generation, generation);

    if (!pool_init()) {
        atomic_store(&s_started, false);
        return ESP_ERR_NO_MEM;
    }
    esp_err_t result = bsp_mic_rx_uart_init();
    if (result == ESP_OK) {
        s_uart_task = xTaskCreateStatic(uart_task,
                                        "mic_uart",
                                        MIC_UART_TASK_STACK_BYTES,
                                        NULL,
                                        MIC_TASK_PRIORITY,
                                        s_uart_task_stack,
                                        &s_uart_task_state);
    }
    if (result == ESP_OK && s_uart_task == NULL) {
        result = ESP_ERR_NO_MEM;
    }
    portENTER_CRITICAL(&s_stats_lock);
    s_stats.control_start_result = result;
    portEXIT_CRITICAL(&s_stats_lock);
    if (result != ESP_OK) {
        cleanup_drivers();
        sv_mic_telemetry_begin(0);
        atomic_store(&s_connection_epoch, 0u);
        atomic_store(&s_audio_generation, 0u);
        atomic_store(&s_started, false);
        return result;
    }

    /* Finish the initial attempt before admitting retries from the USB worker. */
    const esp_err_t audio_result = start_audio();
    atomic_store_explicit(&s_ready, true, memory_order_release);
    ESP_LOGI(TAG, "JL RX control ready");
    if (audio_result == ESP_OK) {
        ESP_LOGI(TAG, "JL RX audio ready: %uHz stereo input", (unsigned)MIC_I2S_INPUT_RATE);
    } else {
        ESP_LOGW(TAG, "AW audio unavailable: %s", esp_err_to_name(audio_result));
    }
    return ESP_OK;
}

bool slashvibe_mic_control_runtime_is_started(void)
{
    return atomic_load_explicit(&s_started, memory_order_acquire);
}

bool slashvibe_mic_control_runtime_is_ready(void)
{
    return atomic_load_explicit(&s_ready, memory_order_acquire);
}

float slashvibe_mic_control_audio_level(void)
{
    portENTER_CRITICAL(&s_stats_lock);
    const uint64_t sum = s_audio_level_snapshot;
    const uint32_t measured_ms = s_audio_level_ms;
    const uint32_t epoch = s_audio_level_epoch;
    const uint32_t generation = s_audio_level_generation;
    portEXIT_CRITICAL(&s_stats_lock);
    if ((uint32_t)(now_ms() - measured_ms) >= 100u ||
        epoch != atomic_load_explicit(&s_connection_epoch, memory_order_relaxed) ||
        generation != atomic_load_explicit(&s_audio_generation, memory_order_relaxed)) {
        return 0u;
    }
    /* Equivalent to 20*log10(RMS) in HTML; S16 is normalized to [-1, 1] first.
     * -60 dBFS is mapped to 0, and -18 dBFS is mapped to 1. */
    if (sum == 0u) return 0.0f;
    const float mean_square = (float)sum /
        (MIC_LEVEL_WINDOW_SAMPLES * 32768.0f * 32768.0f);
    const float level = (10.0f * log10f(mean_square) + 60.0f) / 42.0f;
    return level < 0.0f ? 0.0f : level > 1.0f ? 1.0f : level;
}

esp_err_t sv_mic_rx_uart_stats(sv_mic_rx_uart_stats_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    if(!atomic_load_explicit(&s_ready, memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&s_stats_lock);
    *out = (sv_mic_rx_uart_stats_t){
        .epoch = atomic_load(&s_connection_epoch), .rx_frames = s_stats.uart_rx_records,
        .tx_frames = s_stats.uart_tx_records, .read_errors = s_stats.uart_read_errors,
        .frame_errors = s_stats.uart_frame_errors,
    };
    portEXIT_CRITICAL(&s_stats_lock);
    return ESP_OK;
}

esp_err_t sv_mic_capture_stats(sv_mic_capture_stats_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    if(!sv_mic_pcm_pool_ready()) return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&s_stats_lock);
    *out = (sv_mic_capture_stats_t){
        .generation = atomic_load(&s_audio_generation), .input_rate_hz = MIC_I2S_INPUT_RATE,
        .i2s_frames = s_stats.raw_slot_samples, .timeouts = s_stats.i2s_timeouts,
        .read_errors = s_i2s_bus_errors, .pcm_rate_hz = SLASHVIBE_MIC_AUDIO_SAMPLE_RATE_HZ,
        .samples = s_stats.pcm_samples, .nonzero = s_stats.pcm_nonzero, .peak = (uint16_t)s_stats.pcm_peak,
    };
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    const sv_mic_i2s_snapshot_t latest = s_i2s_snapshot;
#endif
    portEXIT_CRITICAL(&s_stats_lock);
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    out->window = sv_mic_i2s_recent(&latest, out->generation, esp_timer_get_time());
#endif
    return ESP_OK;
}

void slashvibe_mic_control_runtime_get_stats(
    slashvibe_mic_control_runtime_stats_t *stats)
{
    if (stats == NULL) return;
    portENTER_CRITICAL(&s_stats_lock);
    *stats = s_stats;
    stats->i2s_input_rate = MIC_I2S_INPUT_RATE;
    portEXIT_CRITICAL(&s_stats_lock);
    stats->connection_epoch =
        atomic_load_explicit(&s_connection_epoch, memory_order_relaxed);
    stats->route_revision = 1u;
    stats->route_generation =
        atomic_load_explicit(&s_audio_generation, memory_order_relaxed);
    stats->buffered_samples =
        (uint32_t)slashvibe_mic_control_audio_buffered_samples();
    stats->started = atomic_load_explicit(&s_started, memory_order_acquire);
    stats->session_ready = atomic_load_explicit(&s_ready, memory_order_acquire);
    stats->route_running =
        atomic_load_explicit(&s_audio_ready, memory_order_acquire);
    stats->i2s_rx_queue_overflows = bsp_mic_rx_i2s_queue_overflows();
    stats->audio_consumer = (uint8_t)sv_mic_pcm_owner();
    stats->audio_consumer_conflicts = sv_mic_pcm_conflicts();
    stats->uart_stack_low_water_bytes = s_uart_task != NULL
        ? (uint32_t)uxTaskGetStackHighWaterMark(s_uart_task)
        : 0U;
    stats->i2s_stack_low_water_bytes = stats->route_running && s_i2s_task != NULL
        ? (uint32_t)uxTaskGetStackHighWaterMark(s_i2s_task)
        : 0U;
}
