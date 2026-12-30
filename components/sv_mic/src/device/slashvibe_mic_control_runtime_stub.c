#include "slashvibe_mic_control_runtime.h"
#include "pcm_pool.h"
#include "sv_mic/sv_mic_diagnostics.h"

#include <stddef.h>
#include <string.h>

esp_err_t slashvibe_mic_control_runtime_start(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_mic_control_audio_prepare(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t slashvibe_mic_control_audio_start(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

void slashvibe_mic_control_set_input_sink(sv_mic_input_sink_t sink) { (void)sink; }

bool slashvibe_mic_control_runtime_is_started(void)
{
    return false;
}

bool slashvibe_mic_control_runtime_is_ready(void)
{
    return false;
}

float slashvibe_mic_control_audio_level(void)
{
    return 0.0f;
}

slashvibe_mic_audio_frame_t *sv_mic_pcm_pool_take(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return NULL;
}

void sv_mic_pcm_pool_limit_preroll(bool incoming) { (void)incoming; }
void sv_mic_pcm_pool_discard_preroll(void) {}
bool sv_mic_pcm_pool_ready(void)
{
    return false;
}

bool slashvibe_mic_control_audio_frame_is_current(
    const slashvibe_mic_audio_frame_t *frame)
{
    (void)frame;
    return false;
}

bool slashvibe_mic_control_audio_packet_begin(
    const slashvibe_mic_audio_binding_t *binding,
    uint32_t timeout_ms)
{
    (void)binding;
    (void)timeout_ms;
    return false;
}

void slashvibe_mic_control_audio_packet_end(void) {}

bool sv_mic_pcm_pool_return(slashvibe_mic_audio_frame_t *frame)
{
    (void)frame;
    return false;
}

void slashvibe_mic_control_note_uac_underflow(void) {}

void slashvibe_mic_control_note_uac_zero_samples(size_t samples)
{
    (void)samples;
}

void slashvibe_mic_control_note_uac_discontinuity(void) {}

size_t slashvibe_mic_control_audio_buffered_samples(void)
{
    return 0U;
}



bool slashvibe_mic_control_event_is_current(
    const sv_input_event_t *event)
{
    (void)event;
    return false;
}

bool slashvibe_mic_control_epoch_is_current(uint32_t connection_epoch)
{
    (void)connection_epoch;
    return false;
}



void slashvibe_mic_control_runtime_get_stats(
    slashvibe_mic_control_runtime_stats_t *stats)
{
    if(stats != NULL) memset(stats, 0, sizeof(*stats));
}

bool slashvibe_mic_control_pair_take(uint8_t payload[8], uint32_t timeout_ms)
{
    (void)payload;
    (void)timeout_ms;
    return false;
}

esp_err_t slashvibe_mic_control_pair_send(const uint8_t payload[8])
{
    (void)payload;
    return ESP_ERR_NOT_SUPPORTED;
}

#include "slashvibe_mic_ota_channel.h"
bool slashvibe_mic_ota_active(void) { return false; }
bool slashvibe_mic_ota_claim(void) { return false; }
void slashvibe_mic_ota_release(void) {}
esp_err_t slashvibe_mic_ota_send(uint16_t sequence, const uint8_t *payload, uint16_t length)
{ (void)sequence; (void)payload; (void)length; return ESP_ERR_NOT_SUPPORTED; }
esp_err_t slashvibe_mic_ota_take(slashvibe_mic_ota_record_t *record, uint32_t timeout_ms)
{ (void)record; (void)timeout_ms; return ESP_ERR_NOT_SUPPORTED; }

bool slashvibe_mic_control_exchange_active(void) { return false; }
esp_err_t slashvibe_mic_control_hall_exchange(uint8_t operation,
    const slashvibe_mic_exchange_context_t *exchange, slashvibe_mic_hall_snapshot_t *snapshot)
{ (void)operation; (void)exchange; (void)snapshot; return ESP_ERR_NOT_SUPPORTED; }

esp_err_t slashvibe_mic_control_remote_exchange(uint8_t operation, uint16_t value,
    const slashvibe_mic_exchange_context_t *exchange, slashvibe_mic_remote_snapshot_t *snapshot)
{
    (void)operation; (void)value; (void)exchange; (void)snapshot;
    return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t slashvibe_mic_control_remote_sample(slashvibe_mic_remote_snapshot_t *snapshot, uint32_t *age_ms)
{
    (void)snapshot; (void)age_ms;
    return ESP_ERR_NOT_SUPPORTED;
}


void slashvibe_mic_control_tx_peer_rebound(uint32_t expected_rx_epoch) { (void)expected_rx_epoch; }

esp_err_t sv_mic_rx_uart_stats(sv_mic_rx_uart_stats_t *out)
{
    return out ? ESP_ERR_NOT_SUPPORTED : ESP_ERR_INVALID_ARG;
}

esp_err_t sv_mic_capture_stats(sv_mic_capture_stats_t *out)
{
    return out ? ESP_ERR_NOT_SUPPORTED : ESP_ERR_INVALID_ARG;
}

esp_err_t sv_mic_tx_exchange(uint8_t action, uint8_t arg,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    (void)action; (void)arg; (void)exchange; (void)reply;
    if (issued) *issued = false;
    return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t sv_mic_tx_play_custom(const sv_ac710_haptic_custom_t *custom,
    const slashvibe_mic_exchange_context_t *exchange, sv_mic_tx_reply_t *reply, bool *issued)
{
    (void)custom;
    return sv_mic_tx_exchange(SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, exchange, reply, issued);
}

uint32_t sv_mic_tx_source_generation(void)
{
    return 0;
}

esp_err_t sv_mic_imu_read(sv_mic_imu_snapshot_t *out)
{
    (void)out;
    return ESP_ERR_NOT_SUPPORTED;
}
