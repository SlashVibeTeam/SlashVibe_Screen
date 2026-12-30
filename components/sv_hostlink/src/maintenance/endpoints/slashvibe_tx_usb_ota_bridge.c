#include "sv_hostlink_maintenance.h"
#include "slashvibe_mic_ota_channel.h"
#include "slashvibe_mic_ota_timeouts.h"
#include "slashvibe_tx_usb_ota_bridge.h"

#include "hostlink/bridge_reply.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "bsp/mic_tx_usb.h"

typedef struct {
    bool active;
    sv_bridge_origin_t origin;
    uint32_t expected_offset;
    uint32_t status_generation;
    uint32_t request_id;
    uint32_t display_id;
    bool end_sent;
    uint64_t deadline_us;
} tx_ota_pending_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static tx_ota_pending_t s_pending;
static bool s_end_uncertain;
static bool s_reconcile_only;
static bool s_maintenance_uncertain;
/* Dock notifications can resume after a silent transfer. The maintenance
 * interlocks above must still wait for an explicit reconciliation. */
static uint64_t s_dock_activity_until_us;
#define TX_DOCK_ACTIVITY_US \
    ((uint64_t)(SV_MIC_OTA_END_TIMEOUT_MS + SV_MIC_OTA_HOST_MARGIN_MS) * 1000U)
/* Only the CDC reader updates this state. The USB callback uses the queued copy
 * so a late reply cannot overwrite the next operation. */
static uint32_t s_display_id;
/* STATUS can race a CDC disconnect after the transport has reconciled END.
 * Keep the display notification pending under s_lock for this update only. */
static uint32_t s_display_end_id;

static bool ota_status_is_active(const slashvibe_tx_usb_ota_status_t *status)
{
    return status->valid &&
        ((status->state >= SLASHVIBE_TX_USB_OTA_STATE_ENTERING &&
          status->state <= SLASHVIBE_TX_USB_OTA_STATE_ABORTING) ||
         status->state == SLASHVIBE_TX_USB_OTA_STATE_BUSY);
}

bool slashvibe_tx_usb_ota_bridge_has_recent_activity(void)
{
    portENTER_CRITICAL(&s_lock);
    const uint64_t until_us = s_dock_activity_until_us;
    portEXIT_CRITICAL(&s_lock);
    return (uint64_t)esp_timer_get_time() < until_us;
}

bool slashvibe_tx_usb_ota_bridge_is_active(void)
{
    slashvibe_tx_usb_ota_bridge_poll();
    portENTER_CRITICAL(&s_lock);
    const bool pending = s_pending.active || s_maintenance_uncertain;
    portEXIT_CRITICAL(&s_lock);
    slashvibe_tx_usb_runtime_status_t status = {0};
    slashvibe_tx_usb_runtime_get_status(&status);
    /* BEGIN can be in flight before the first ENTERING status, and BUSY can
     * describe an outstanding asynchronous flash write. Both retain ownership. */
    return pending || ota_status_is_active(&status.session.ota);
}

static void write_u16_le(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void write_u32_le(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static uint16_t read_u16_le(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

void slashvibe_tx_usb_ota_bridge_poll(void)
{
    tx_ota_pending_t expired = {0};
    slashvibe_tx_usb_runtime_status_t runtime = {0};
    slashvibe_tx_usb_runtime_get_status(&runtime);
    const slashvibe_tx_usb_send_failure_t *failure = &runtime.last_ota_send_failure;
    bool send_failed = false;
    const uint64_t now_us = (uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    send_failed = s_pending.active && failure->valid &&
        failure->request_id != 0u && failure->request_id == s_pending.request_id;
    if (s_pending.active && (send_failed || now_us >= s_pending.deadline_us)) {
        expired = s_pending;
        memset(&s_pending, 0, sizeof(s_pending));
    }
    portEXIT_CRITICAL(&s_lock);
    if (expired.active && send_failed) {
        /* Preserve maintenance/END uncertainty. Native errors can mean a
         * partial write; the existing sender reconciles through QUERY. */
        char reason[150];
        snprintf(reason, sizeof(reason), "tx send failed request=%" PRIu32 " wire=%u op=%u offset=%" PRIu32
                 " stage=%u elapsed_us=%" PRIu32, failure->request_id, failure->wire_sequence,
                 failure->op, failure->offset, failure->stage, failure->elapsed_us);
        sv_bridge_error(&expired.origin, failure->result, reason);
    } else if (expired.active) sv_bridge_error(&expired.origin, ESP_ERR_TIMEOUT, "tx ota response timeout");
}

static bool status_completes_request(
    const tx_ota_pending_t *pending,
    const slashvibe_tx_usb_ota_status_t *status)
{
    switch (pending->origin.type) {
    case USB_OTA_BIN_TYPE_TX_OTA_QUERY:
        return true;
    case USB_OTA_BIN_TYPE_TX_OTA_BEGIN:
        return status->state == SLASHVIBE_TX_USB_OTA_STATE_READY;
    case USB_OTA_BIN_TYPE_TX_OTA_DATA:
        return status->state == SLASHVIBE_TX_USB_OTA_STATE_RECEIVING &&
               status->next_offset == pending->expected_offset;
    case USB_OTA_BIN_TYPE_TX_OTA_END:
        return status->state == SLASHVIBE_TX_USB_OTA_STATE_REBOOT_PENDING;
    case USB_OTA_BIN_TYPE_TX_OTA_ABORT:
        return status->state == SLASHVIBE_TX_USB_OTA_STATE_ABORTING ||
               status->state == SLASHVIBE_TX_USB_OTA_STATE_RUNNING;
    default:
        return false;
    }
}

static void ota_status_received(const slashvibe_tx_usb_ota_status_t *status,
                                uint32_t request_id,
                                void *context)
{
    (void)context;
    if (status == NULL) return;
    slashvibe_tx_usb_ota_bridge_poll();
    tx_ota_pending_t pending = {0};
    bool failed = false;
    bool completed = false;
    portENTER_CRITICAL(&s_lock);
    if (ota_status_is_active(status)) {
        s_dock_activity_until_us = (uint64_t)esp_timer_get_time() + TX_DOCK_ACTIVITY_US;
    }
    if (s_pending.active &&
        request_id == s_pending.request_id &&
        status->generation != s_pending.status_generation) {
        pending = s_pending;
        failed = status->state >= SLASHVIBE_TX_USB_OTA_STATE_BUSY;
        completed = status_completes_request(&pending, status);
        if(pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_QUERY && completed && !failed)
            s_reconcile_only = false;
        if (pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_QUERY &&
            status->state == SLASHVIBE_TX_USB_OTA_STATE_RUNNING &&
            status->next_offset == 0u) s_end_uncertain = false;
        if ((pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_QUERY ||
             pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_ABORT) &&
            status->state == SLASHVIBE_TX_USB_OTA_STATE_RUNNING &&
            status->next_offset == 0u) {
            s_maintenance_uncertain = false;
            s_dock_activity_until_us = 0;
        }
        if (failed || completed) memset(&s_pending, 0, sizeof(s_pending));
    }
    portEXIT_CRITICAL(&s_lock);
    if (!pending.active) return;
    sv_bridge_status(&pending.origin, status->state, status->detail, status->next_offset,
                     status->max_chunk, status->current_revision);
    if (completed && pending.display_id && sv_bridge_current(&pending.origin)) {
        if (pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_DATA) {
            sv_hostlink_maintenance_display_progress(pending.display_id, status->next_offset);
        } else if (pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_END) {
            sv_hostlink_maintenance_display_verifying(pending.display_id);
        } else if (pending.origin.type == USB_OTA_BIN_TYPE_TX_OTA_QUERY) {
            const bool running = status->valid && status->state == SLASHVIBE_TX_USB_OTA_STATE_RUNNING &&
                status->detail == 0 && status->next_offset == 0 &&
                status->max_chunk == SLASHVIBE_TX_USB_OTA_CHUNK_MAX;
            sv_hostlink_maintenance_display_query(pending.display_id,
                running ? status->current_revision : 0, pending.end_sent);
            if (pending.end_sent) {
                portENTER_CRITICAL(&s_lock);
                if (s_display_end_id == pending.display_id) {
                    s_display_end_id = 0;
                }
                portEXIT_CRITICAL(&s_lock);
            }
        }
    }
    if (failed) {
        sv_bridge_error(&pending.origin, ESP_FAIL, "tx ota rejected; inspect state/detail");
    } else if (completed) {
        sv_bridge_ack(&pending.origin, status->next_offset);
    }
}

void slashvibe_tx_usb_ota_bridge_disconnect(void)
{
    portENTER_CRITICAL(&s_lock);
    s_reconcile_only |= s_maintenance_uncertain || s_end_uncertain;
    memset(&s_pending, 0, sizeof(s_pending));
    portEXIT_CRITICAL(&s_lock);
    /* Reconcile after a reconnect, but restart the stability window. */
    sv_hostlink_maintenance_display_query(s_display_id, 0, false);
}

void slashvibe_tx_usb_ota_bridge_init(void)
{
    portENTER_CRITICAL(&s_lock);
    memset(&s_pending, 0, sizeof(s_pending));
    s_end_uncertain = false;
    s_reconcile_only = false;
    s_maintenance_uncertain = false;
    s_dock_activity_until_us = 0;
    s_display_id = 0;
    s_display_end_id = 0;
    portEXIT_CRITICAL(&s_lock);
    slashvibe_tx_usb_runtime_set_ota_status_callback(ota_status_received, NULL);
}

static bool is_tx_ota_type(uint8_t type)
{
    return type >= USB_OTA_BIN_TYPE_TX_OTA_BEGIN &&
           type <= USB_OTA_BIN_TYPE_TX_OTA_QUERY;
}

bool slashvibe_tx_usb_ota_bridge_process(const usb_ota_bin_frame_t *frame, uint32_t generation)
{
    if (frame == NULL || !is_tx_ota_type(frame->type)) return false;

    const sv_bridge_origin_t origin = sv_bridge_origin(frame, generation);
    if (sv_hostlink_maintenance_platform()->controller_command_active() &&
        (frame->type == USB_OTA_BIN_TYPE_TX_OTA_BEGIN || !slashvibe_tx_usb_ota_bridge_is_active())) {
        sv_bridge_error(&origin, ESP_ERR_INVALID_STATE, "Hall exchange active");
        return true;
    }
    if (slashvibe_mic_ota_active()) {
        sv_bridge_error(&origin, ESP_ERR_INVALID_STATE, "RX UART OTA active");
        return true;
    }

    const esp_err_t start_result = slashvibe_tx_usb_runtime_init();
    if(start_result != ESP_OK) {
        sv_bridge_error(&origin, start_result, "tx usb lazy start failed");
        return true;
    }

    slashvibe_tx_usb_ota_bridge_poll();
    const uint64_t now_us = (uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    const bool busy = s_pending.active;
    const bool query_only = (s_end_uncertain || s_reconcile_only) && frame->type != USB_OTA_BIN_TYPE_TX_OTA_QUERY;
    portEXIT_CRITICAL(&s_lock);
    if (query_only) {
        sv_bridge_error(&origin, ESP_ERR_INVALID_STATE, "maintenance outcome uncertain; QUERY only");
        return true;
    }
    if (busy) {
        sv_bridge_error(&origin, ESP_ERR_INVALID_STATE, "tx ota request pending");
        return true;
    }

    uint8_t payload[SLASHVIBE_AW_UART_OTA_TX_MAX_PAYLOAD];
    uint16_t payload_length = 0u;
    uint32_t expected_offset = 0u;
    switch (frame->type) {
    case USB_OTA_BIN_TYPE_TX_OTA_BEGIN:
    {
        if (frame->payload_len != 14 || !frame->payload || !read_u32_le(frame->payload + 2)) {
            sv_bridge_error(&origin, ESP_ERR_INVALID_ARG, "begin requires CRC16, revision and product ID");
            return true;
        }
        const uint8_t *product = frame->payload + 6;
        uint32_t image_max = SLASHVIBE_TX_USB_OTA_IMAGE_MAX;
        if (!memcmp(product, SLASHVIBE_TX_USB_OTA_AC710_PRODUCT_ID, SLASHVIBE_TX_USB_OTA_PRODUCT_ID_SIZE))
            image_max = SLASHVIBE_TX_USB_OTA_AC710_IMAGE_MAX;
        else if (memcmp(product, SLASHVIBE_TX_USB_OTA_PRODUCT_ID, SLASHVIBE_TX_USB_OTA_PRODUCT_ID_SIZE)) {
            sv_bridge_error(&origin, ESP_ERR_INVALID_ARG, "unsupported TX product ID");
            return true;
        }
        if (frame->arg0 == 0u || frame->arg0 > image_max) {
            sv_bridge_error(&origin, ESP_ERR_INVALID_ARG, "image exceeds selected TX bank capacity");
            return true;
        }
        payload[0] = SLASHVIBE_TX_USB_OTA_OP_BEGIN;
        write_u32_le(payload + 1u, frame->arg0);
        write_u16_le(payload + 5u, read_u16_le(frame->payload));
        memcpy(payload + 7u, product, SLASHVIBE_TX_USB_OTA_PRODUCT_ID_SIZE);
        write_u32_le(payload + 15u, read_u32_le(frame->payload + 2u));
        payload_length = SLASHVIBE_TX_USB_OTA_BEGIN_PAYLOAD_SIZE;
        break;
    }
    case USB_OTA_BIN_TYPE_TX_OTA_DATA:
        if (frame->payload_len == 0u ||
            frame->payload_len > SLASHVIBE_TX_USB_OTA_CHUNK_MAX ||
            frame->arg0 > UINT32_MAX - frame->payload_len) {
            sv_bridge_error(&origin, ESP_ERR_INVALID_ARG, "data payload must be 1..192 bytes");
            return true;
        }
        payload[0] = SLASHVIBE_TX_USB_OTA_OP_DATA;
        write_u32_le(payload + 1u, frame->arg0);
        memcpy(payload + SLASHVIBE_TX_USB_OTA_DATA_PREFIX_SIZE,
               frame->payload, frame->payload_len);
        payload_length = SLASHVIBE_TX_USB_OTA_DATA_PREFIX_SIZE +
                         frame->payload_len;
        expected_offset = frame->arg0 + frame->payload_len;
        break;
    case USB_OTA_BIN_TYPE_TX_OTA_END:
    case USB_OTA_BIN_TYPE_TX_OTA_ABORT:
    case USB_OTA_BIN_TYPE_TX_OTA_QUERY:
        if (frame->payload_len != 0u || frame->arg0 != 0u) {
            sv_bridge_error(&origin, ESP_ERR_INVALID_ARG, "command payload must be empty");
            return true;
        }
        payload[0] = frame->type == USB_OTA_BIN_TYPE_TX_OTA_END ?
            SLASHVIBE_TX_USB_OTA_OP_END :
            frame->type == USB_OTA_BIN_TYPE_TX_OTA_ABORT ?
            SLASHVIBE_TX_USB_OTA_OP_ABORT : SLASHVIBE_TX_USB_OTA_OP_QUERY;
        payload_length = 1u;
        break;
    default:
        return false;
    }

    tx_ota_pending_t pending = {
        .active = true,
        .origin = origin,
        .display_id = s_display_id,
        .expected_offset = expected_offset,
        .deadline_us = now_us + slashvibe_mic_ota_request_timeout_us(payload[0]),
    };
    slashvibe_tx_usb_runtime_status_t runtime_status = {0};
    bool raced_busy = false;
    esp_err_t result = ESP_OK;
    portENTER_CRITICAL(&s_lock);
    if(s_pending.active) {
        raced_busy = true;
    } else {
        /* Snapshot the last status while callbacks are excluded, then enqueue
         * the command before releasing the bridge lock. A callback that was
         * already parsed for the previous request carries this same
         * generation and cannot complete the new host sequence. */
        slashvibe_tx_usb_runtime_get_status(&runtime_status);
        pending.status_generation = runtime_status.session.ota.generation;
        pending.end_sent = s_end_uncertain ||
            (pending.display_id && pending.display_id == s_display_end_id);
        s_pending = pending;
        result = slashvibe_tx_usb_runtime_send_ota_tracked(payload, payload_length,
                                                         &s_pending.request_id);
        if (result == ESP_OK && frame->type == USB_OTA_BIN_TYPE_TX_OTA_END) {
            s_end_uncertain = true;
            s_display_end_id = pending.display_id;
        }
        if (result == ESP_OK && frame->type != USB_OTA_BIN_TYPE_TX_OTA_QUERY) {
            s_maintenance_uncertain = true;
            s_dock_activity_until_us = now_us + TX_DOCK_ACTIVITY_US;
        }
        if(result != ESP_OK) memset(&s_pending, 0, sizeof(s_pending));
    }
    portEXIT_CRITICAL(&s_lock);
    if(raced_busy) {
        sv_bridge_error(&origin, ESP_ERR_INVALID_STATE, "tx ota request pending");
        return true;
    }
    if (result == ESP_OK && frame->type == USB_OTA_BIN_TYPE_TX_OTA_BEGIN) {
        s_display_id = sv_hostlink_maintenance_display_begin(2, frame->arg0,
                                                            read_u32_le(frame->payload + 2));
    }
    if (result != ESP_OK) {
        sv_bridge_error(&origin, result, "tx usb not ready");
    }
    return true;
}
