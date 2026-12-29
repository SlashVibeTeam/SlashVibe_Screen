#ifndef SLASHVIBE_MIC_CONTROL_RUNTIME_H
#define SLASHVIBE_MIC_CONTROL_RUNTIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "slashvibe_mic_audio.h"
#include "slashvibe_mic_control_protocol.h"
#include "slashvibe_mic_control_state.h"
#include "slashvibe_ac710_power.h"
#include "slashvibe_mic_hall.h"
#include "sv_mic/sv_mic_tx_control.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t power_rx_records;
    uint32_t power_payload_errors;
    uint32_t power_query_errors;
    uint32_t pair_rx_records;
    uint32_t pair_queue_overflows;
    uint32_t ota_queue_overflows;
    uint32_t uart_rx_records;
    uint32_t uart_tx_records;
    uint32_t uart_tx_errors;
    uint32_t i2s_frames;
    uint32_t i2s_input_rate;
    uint32_t raw_slot_samples;
    uint32_t raw_left_nonzero;
    uint32_t raw_right_nonzero;
    uint32_t raw_left_peak;
    uint32_t raw_right_peak;
    uint32_t pcm_samples;
    uint32_t pcm_nonzero;
    uint32_t pcm_peak;

    uint32_t i2s_timeouts;
    uint32_t i2s_read_errors;
    uint32_t i2s_rx_queue_overflows;
    uint32_t audio_pool_exhaustions;
    uint32_t audio_ready_overflows;
    uint32_t audio_preroll_evictions;
    uint32_t audio_consumer_conflicts;
    uint32_t uac_underflows;
    uint32_t uac_zero_samples;
    uint32_t sequence_gaps;
    uint32_t unsupported_messages;
    uint32_t control_event_overflows;
    uint32_t control_event_suppressed;
    uint32_t uac_discontinuities;
    uint32_t uart_frame_errors;
    slashvibe_mic_uart_protocol_counters_t uart_protocol_errors;
    uint32_t control_payload_errors;
    uint32_t status_records;
    uint32_t last_uart_activity_ms;
    uint32_t connection_epoch;
    uint32_t route_revision;
    uint32_t route_generation;
    uint32_t buffered_samples;
    bool started;
    /* Local driver/task readiness; neither field asserts AW peer liveness. */
    bool session_ready;
    bool route_running;
    esp_err_t control_start_result;
    esp_err_t audio_start_result;
    uint32_t uart_rx_bytes;
    uint32_t uart_read_errors;
    uint32_t uart_partial_record_bytes;
    uint32_t uart_stack_low_water_bytes;
    uint32_t i2s_stack_low_water_bytes;
    uint8_t audio_consumer;
} slashvibe_mic_control_runtime_stats_t;

typedef esp_err_t (*sv_mic_input_sink_t)(const sv_input_physical_state_t *sample,
                                         const sv_input_event_t *edges, unsigned count);

typedef bool (*slashvibe_mic_control_input_gate_t)(
    const sv_input_event_t *event, void *context);
void slashvibe_mic_control_set_input_gate(slashvibe_mic_control_input_gate_t gate, void *context);
bool slashvibe_mic_control_input_allowed(const sv_input_event_t *event);

esp_err_t slashvibe_mic_control_runtime_start(void);
esp_err_t slashvibe_mic_control_audio_prepare(void);
/* Task context only. Retry I2S setup after control startup without rebuilding
 * UART or the frame pool. Concurrent setup returns ESP_ERR_NOT_FINISHED. */
esp_err_t slashvibe_mic_control_audio_start(void);
void slashvibe_mic_control_set_input_sink(sv_mic_input_sink_t sink);
bool slashvibe_mic_control_runtime_is_started(void);
bool slashvibe_mic_control_runtime_is_ready(void);
/* Beam V87 volume (0..1): Mapping of RMS/dBFS for the last 1024 PCM samples.
 * Only return values exceeding 100 ms or returning 0 after a route switch will be considered.
 * Only the volume snapshot is read, without consuming the audio queue. It can be called by the UI task. */
float slashvibe_mic_control_audio_level(void);
bool slashvibe_mic_control_audio_frame_is_current(
    const slashvibe_mic_audio_frame_t *frame);
bool slashvibe_mic_control_audio_packet_begin(
    const slashvibe_mic_audio_binding_t *binding,
    uint32_t timeout_ms);
void slashvibe_mic_control_audio_packet_end(void);
void slashvibe_mic_control_note_uac_underflow(void);
void slashvibe_mic_control_note_uac_zero_samples(size_t samples);
void slashvibe_mic_control_note_uac_discontinuity(void);
size_t slashvibe_mic_control_audio_buffered_samples(void);
bool slashvibe_mic_control_event_is_current(
    const sv_input_event_t *event);
bool slashvibe_mic_control_epoch_is_current(uint32_t connection_epoch);
/* AC710 channel 4: bounded queue, consumed by the single pair coordinator. */
bool slashvibe_mic_control_pair_take(uint8_t payload[8], uint32_t timeout_ms);
esp_err_t slashvibe_mic_control_pair_send(const uint8_t payload[8]);
/* Absolute deadline in monotonic milliseconds (low 32 bits), < INT32_MAX ms away.
 * The optional generation check must be non-blocking and safe on the worker. */
typedef struct {
    uint32_t deadline_ms;
    uint32_t connection_generation;
    bool (*is_current)(uint32_t connection_generation);
} slashvibe_mic_exchange_context_t;

/* ESP_OK means a complete reply. Check the device result separately. */
esp_err_t slashvibe_mic_control_hall_exchange(uint8_t operation,
    const slashvibe_mic_exchange_context_t *exchange, slashvibe_mic_hall_snapshot_t *snapshot);
/* Local START argument: take range_mv from the ownership probe under the same claim. */
#define SLASHVIBE_REMOTE_KEEP_RANGE UINT16_MAX
esp_err_t slashvibe_mic_control_remote_exchange(uint8_t operation, uint16_t value,
    const slashvibe_mic_exchange_context_t *exchange, slashvibe_mic_remote_snapshot_t *snapshot);
esp_err_t slashvibe_mic_control_remote_sample(slashvibe_mic_remote_snapshot_t *snapshot, uint32_t *age_ms);
/* V6 Hall and V7 TX controls share a slot. Both OTA and pairing must check it. */
bool slashvibe_mic_control_exchange_active(void);
/* Call only from a worker with an absolute deadline. ESP_OK indicates a matching
 * reply. Check reply.error for the outcome. On failure, *issued means the action
 * may have been sent and must never be replayed with a new transaction ID. */
esp_err_t sv_mic_tx_exchange(uint8_t action, uint8_t arg,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued);
/* Same worker/deadline and reply contract. No replay after issuing playback.
 * The parameters are copied for this exchange and never retained by reference. */
esp_err_t sv_mic_tx_play_custom(const sv_ac710_haptic_custom_t *custom,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued);
/* Copy the latest six-axis snapshot without blocking or starting acquisition. */
esp_err_t sv_mic_imu_read(sv_mic_imu_snapshot_t *out);
/* Nonblocking generation for expiring old commands after a source change,
 * UART failure or RX firmware update. */
uint32_t sv_mic_tx_source_generation(void);
/* The coordinator has RX confirmation of a peer change; discard old TX observations. */
void slashvibe_mic_control_tx_peer_rebound(uint32_t expected_rx_epoch);
void slashvibe_mic_control_runtime_get_stats(
    slashvibe_mic_control_runtime_stats_t *stats);

#ifdef __cplusplus
}
#endif

#endif
