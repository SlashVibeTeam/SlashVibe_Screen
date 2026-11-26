#include "checks.h"
#include "bsp/mic_tx_usb.h"
#include "deadline.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "slashvibe_mic_control_runtime.h"

esp_err_t sv_smoke_rx_check(int64_t deadline_us, sv_smoke_result_t *out)
{
    *out = (sv_smoke_result_t){.expected_count = 1};
    if(!sv_smoke_remaining_ms(deadline_us)) return ESP_ERR_TIMEOUT;
    sv_mic_rx_uart_stats_t before, after;
    esp_err_t result = sv_mic_rx_uart_stats(&before);
    if(result != ESP_OK) return result;
    out->epoch = before.epoch;
    if(!before.epoch) return ESP_ERR_INVALID_STATE;
    const slashvibe_mic_exchange_context_t exchange = {
        .deadline_ms = (uint32_t)(deadline_us / 1000),
        .connection_generation = before.epoch,
        .is_current = slashvibe_mic_control_epoch_is_current,
    };
    slashvibe_mic_remote_snapshot_t reply;
    /* The QUERY can only be sent once. Tokens, complete shards, and levels must be verified by the original exchange owner.
     * The round-trip passes through RX and pairs with TX, and does not consider background telemetry or cache snapshots as part of this response. */
    result = slashvibe_mic_control_remote_exchange(SLASHVIBE_REMOTE_QUERY, 0, &exchange, &reply);
    if(result != ESP_OK) return result;
    result = sv_mic_rx_uart_stats(&after);
    if(result != ESP_OK) return result;
    if(after.epoch != before.epoch || !slashvibe_mic_control_epoch_is_current(before.epoch)) return ESP_ERR_INVALID_STATE;
    uint32_t received = after.rx_frames - before.rx_frames;
    uint32_t sent = after.tx_frames - before.tx_frames;
    if(!received || received >= UINT32_C(0x80000000) || !sent || sent >= UINT32_C(0x80000000) || !reply.hall.transaction)
        return ESP_FAIL;
    if(reply.hall.result == 2) return ESP_ERR_NOT_FINISHED;
    if(reply.hall.result != 0) return ESP_FAIL;
    if(!sv_smoke_remaining_ms(deadline_us)) return ESP_ERR_TIMEOUT;
    out->count = 1;
    out->first_sequence = out->last_sequence = reply.hall.transaction;
    return ESP_OK;
}


esp_err_t sv_smoke_pogo_check(int64_t deadline_us, sv_smoke_result_t *out)
{
    *out = (sv_smoke_result_t){.expected_count = 1};
    uint32_t remaining = sv_smoke_remaining_ms(deadline_us);
    if(!remaining) return ESP_ERR_TIMEOUT;
    if(remaining > 15000) remaining = 15000;
    bsp_mic_tx_usb_ping_receipt_t receipt;
    esp_err_t result = bsp_mic_tx_usb_probe_ping(remaining, &receipt);
    out->request_id = receipt.request_id;
    out->epoch = receipt.generation;
    out->first_sequence = out->last_sequence = receipt.inner_sequence;
    if(result != ESP_OK) return result;
    if(!receipt.request_id || !receipt.wire_sequence || !receipt.inner_sequence) return ESP_FAIL;
    slashvibe_tx_usb_runtime_status_t status;
    slashvibe_tx_usb_runtime_get_status(&status);
    if(!status.session.enumerated || !status.session.protocol_ready ||
       status.session.enumerations != receipt.generation || status.session.disconnects != receipt.disconnects)
        return ESP_ERR_INVALID_STATE;
    if(!sv_smoke_remaining_ms(deadline_us)) return ESP_ERR_TIMEOUT;
    out->count = 1;
    return ESP_OK;
}
