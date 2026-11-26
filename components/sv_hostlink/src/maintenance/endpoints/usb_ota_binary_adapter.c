#include "sv_hostlink_maintenance.h"
#include "usb_ota_binary_adapter.h"

#include <string.h>
#include "slashvibe_hostlink_protocol.h"
#include "hostlink/maintenance_frame.h"
#include "hostlink/usb_frame_tx.h"
#include "usb_cdc_runtime.h"
#include "esp_log.h"

#include "esp_err.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_mic_ota_channel.h"
#include "sdkconfig.h"
#include "usb_debug_image_session.h"
#include "sv_hostlink_capture.h"
#include "hostlink/maintenance_request.h"
#include "usb_ota_session_runtime.h"
#ifdef SLASHVIBE_UI_ASSET_OTA
#include "usb_ui_assets_ota.h"
#include "slashvibe_ui_asset_boot.h"
#endif

static bool s_recovery_only;

/* The CDC reader serializes request handling. Bind all synchronous results
 * to the generation that admitted the request, including a long flash write. */
static uint32_t s_request_generation;
static uint32_t s_active_generation;
static uint16_t s_active_sequence;
static uint8_t s_active_operation;

static void note_write(const usb_ota_bin_frame_t *frame)
{
    s_active_generation = s_request_generation;
    s_active_sequence = frame->seq;
    s_active_operation = frame->type;
}

static void emit_result(const uint8_t *bytes, size_t size)
{
    esp_err_t err = size ? sv_usb_frame_write(SV_USB_MAINTENANCE, bytes, size,
                                              s_request_generation, 250) : ESP_ERR_INVALID_SIZE;
    if(err != ESP_OK) ESP_LOGW("ota_usb", "maintenance reply unavailable: %s", esp_err_to_name(err));
}

static void bin_ack(uint16_t seq, uint8_t type, uint32_t arg0, uint16_t len)
{
    const usb_ota_bin_frame_t request = {.seq = seq, .type = type};
    uint8_t body[10];
    emit_result(body, sv_maintenance_ack(body, &request, arg0, len));
}

static void bin_err(uint16_t seq, uint8_t type, esp_err_t err, const char *detail)
{
    const usb_ota_bin_frame_t request = {.seq = seq, .type = type};
    uint8_t body[160];
    emit_result(body, sv_maintenance_error(body, sizeof(body), &request, err, detail));
}

static void get_status(usb_ota_session_runtime_status_t *status)
{
    usb_ota_session_runtime_get_status(status);
}

static void bin_process_frame(const usb_ota_bin_frame_t *frame, void *user_ctx)
{
    (void)user_ctx;
    if (slashvibe_rx_uart_ota_bridge_process(frame, s_request_generation)) return;
    if (slashvibe_tx_usb_ota_bridge_process(frame, s_request_generation)) return;
    uint8_t type = frame->type;
    uint16_t seq = frame->seq;
    uint32_t arg0 = frame->arg0;
    const uint8_t *payload = frame->payload;
    uint16_t payload_len = frame->payload_len;

#ifdef SLASHVIBE_OTA_UI
    if(type == USB_OTA_BIN_TYPE_WORKFLOW_UI) {
        if(s_recovery_only || payload_len != 4 || payload == NULL || arg0 > 5 ||
           payload[0] > 3 || payload[2] > 3 || payload[1] > payload[2] || payload[3] != 0 ||
           (payload[0] == 0 ? payload[1] != 0 : payload[1] == 0) ||
           ((arg0 == 2 || arg0 == 3) && payload[0] == 0)) {
            bin_err(seq, type, ESP_ERR_INVALID_ARG, "invalid OTA UI fields");
        } else if(arg0 == 0 && (usb_ota_session_runtime_is_active() || slashvibe_mic_ota_active() || slashvibe_tx_usb_ota_bridge_is_active())) {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "OTA transfer is active");
        } else if(!sv_hostlink_maintenance_platform()->set_workflow((uint8_t)arg0, payload[0], payload[1], payload[2])) {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "OTA display is not ready");
        } else {
            bin_ack(seq, type, arg0, payload_len);
        }
        return;
    }
#endif

    if(s_recovery_only && type >= USB_OTA_BIN_TYPE_IMAGE_BEGIN &&
       type <= USB_OTA_BIN_TYPE_IMAGE_STATUS) {
        bin_err(seq, type, ESP_ERR_NOT_SUPPORTED, "recovery mode allows OTA only");
        return;
    }
#ifdef SLASHVIBE_UI_ASSET_OTA
    if(type >= USB_OTA_BIN_TYPE_UI_ASSETS_BEGIN && type <= USB_OTA_BIN_TYPE_UI_ASSETS_STATUS) {
        if(s_recovery_only) {
            bin_err(seq, type, ESP_ERR_NOT_SUPPORTED, "resource OTA is unavailable in recovery");
            return;
        }
        esp_err_t result = ESP_OK;
        uint32_t acknowledged = arg0;
        switch(type) {
            case USB_OTA_BIN_TYPE_UI_ASSETS_BEGIN:
                if(payload_len != USB_UI_ASSETS_BEGIN_SIZE) result = ESP_ERR_INVALID_SIZE;
                else if(sv_hostlink_maintenance_platform()->settings_command_active()) result = ESP_ERR_INVALID_STATE;
                else if(!sv_hostlink_maintenance_platform()->image_release_for_ota()) result = ESP_ERR_INVALID_STATE;
                else {
                    sv_hostlink_maintenance_platform()->set_periodic_suppressed(true);
                    result = usb_ui_assets_ota_begin(arg0, payload, payload_len);
                }
                break;
            case USB_OTA_BIN_TYPE_UI_ASSETS_DATA:
                result = usb_ui_assets_ota_write(arg0, payload, payload_len);
                break;
            case USB_OTA_BIN_TYPE_UI_ASSETS_END:
                if(arg0 != 0U || payload_len != 0U) result = ESP_ERR_INVALID_SIZE;
                else {
                    result = usb_ui_assets_ota_finish();
                    usb_ota_session_runtime_status_t status;
                    get_status(&status);
                    acknowledged = (uint32_t)status.written;
                }
                break;
            case USB_OTA_BIN_TYPE_UI_ASSETS_ABORT:
                if(arg0 != 0U || payload_len != 0U) result = ESP_ERR_INVALID_SIZE;
                else {
                    result = usb_ui_assets_ota_abort();
                    if(result == ESP_OK) usb_ota_session_runtime_abort_with_event();
                }
                break;
            case USB_OTA_BIN_TYPE_UI_ASSETS_STATUS:
                if(arg0 != 0U || payload_len != 0U) result = ESP_ERR_INVALID_SIZE;
                else {
                    sv_ui_ota_progress_t status;
                    usb_ui_assets_ota_status(&status);
                    uint8_t body[52];
                    sv_maintenance_header(body, 0x86, frame);
                    body[4] = status.state;
                    body[5] = status.running;
                    body[6] = status.configured;
                    body[7] = status.target;
                    slashvibe_hostlink_write_le32(body+8, status.accepted);
                    slashvibe_hostlink_write_le32(body+12, status.durable);
                    slashvibe_hostlink_write_le32(body+16, status.expected);
                    if(status.has_bundle) memcpy(body+20, status.bundle, sizeof(status.bundle));
                    emit_result(body, status.has_bundle ? sizeof(body) : 20);
                    return;
                }
                break;
            default: break;
        }
        if(result == ESP_OK) {
            if(type == USB_OTA_BIN_TYPE_UI_ASSETS_BEGIN || type == USB_OTA_BIN_TYPE_UI_ASSETS_DATA)
                note_write(frame);
            bin_ack(seq, type, acknowledged, payload_len);
        }
        else bin_err(seq, type, result, "resource transaction rejected");
        if(!usb_ota_session_runtime_is_active()) sv_hostlink_maintenance_platform()->set_periodic_suppressed(false);
        return;
    }
#endif

    switch (type) {
    case 0x30:
    case 0x33:
        if(s_recovery_only || arg0 || payload_len) bin_err(seq, type, ESP_ERR_INVALID_STATE, "capture unavailable");
        else sv_hostlink_capture_request(type, seq, s_request_generation);
        break;
    case USB_OTA_BIN_TYPE_HELLO: {
        if(arg0 || payload_len) {
            bin_err(seq, type, ESP_ERR_INVALID_ARG, "unexpected capability arguments");
            break;
        }
        uint16_t flags = 1;
        const uint8_t *layout = NULL;
        const char *profile = NULL;
        if(!s_recovery_only) {
            flags |= 2U | 32U | 64U;
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE && CONFIG_SLASHVIBE_MIC_AC710_COMPAT
            flags |= 4U;
#endif
#ifdef SLASHVIBE_OTA_UI
            flags |= 16U;
#endif
        }
#ifdef SLASHVIBE_UI_ASSET_OTA
        sv_ui_asset_capability_t assets;
        sv_ui_asset_boot_get_capability(&assets);
        if(!s_recovery_only && assets.supported) {
            flags |= 8U;
            layout = assets.layout_sha256;
            profile = assets.profile;
        }
#endif
        uint8_t body[96];
        emit_result(body, sv_maintenance_capabilities(body, sizeof(body), frame, flags, layout, profile));
        break;
    }

    case USB_OTA_BIN_TYPE_OTA_BEGIN:
        if (payload_len != 32) {
            bin_err(seq, type, ESP_ERR_INVALID_SIZE, "sha payload must be exactly 32 bytes");
            break;
        }
        if(sv_hostlink_maintenance_platform()->settings_command_active()) {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "Hall exchange active");
            break;
        }
        if(!sv_hostlink_maintenance_platform()->image_release_for_ota()) {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "debug image release failed");
            break;
        }
        sv_hostlink_maintenance_platform()->set_periodic_suppressed(true);
        if (usb_ota_session_runtime_begin((size_t)arg0, payload, payload_len)) {
            note_write(frame);
            bin_ack(seq, type, arg0, payload_len);
        } else {
            bin_err(seq, type, ESP_FAIL, "ota begin failed");
            sv_hostlink_maintenance_platform()->set_periodic_suppressed(false);
        }
        break;

    case USB_OTA_BIN_TYPE_OTA_DATA:
        if (payload_len == 0) {
            bin_err(seq, type, ESP_ERR_INVALID_SIZE, "empty data");
            break;
        }
        if (usb_ota_session_runtime_write_chunk((size_t)arg0, payload, payload_len)) {
            note_write(frame);
            bin_ack(seq, type, arg0, payload_len);
        } else {
            bin_err(seq, type, ESP_FAIL, "ota write failed");
            sv_hostlink_maintenance_platform()->set_periodic_suppressed(false);
        }
        break;

    case USB_OTA_BIN_TYPE_OTA_END:
        if (payload_len != 0) {
            bin_err(seq, type, ESP_ERR_INVALID_SIZE, "end payload must be empty");
            break;
        }
        if (usb_ota_session_runtime_finish()) {
            usb_ota_session_runtime_status_t status;
            get_status(&status);
            bin_ack(seq, type, (uint32_t)status.written, 0);
            uint8_t done[32];
            emit_result(done, sv_maintenance_done(done, sizeof(done), frame, status.written, status.partition));
        } else {
            bin_err(seq, type, ESP_FAIL, "ota finish failed");
        }
        sv_hostlink_maintenance_platform()->set_periodic_suppressed(false);
        break;

    case USB_OTA_BIN_TYPE_OTA_ABORT:
#ifdef SLASHVIBE_UI_ASSET_OTA
        if(usb_ui_assets_ota_has_bundle() && usb_ui_assets_ota_abort() != ESP_OK) {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "bundle abort requires reconciliation");
            break;
        }
#endif
        if (usb_ota_session_runtime_is_active()) {
            usb_ota_session_runtime_abort_with_event();
        } else {
            usb_ota_session_runtime_reset();
        }
        bin_ack(seq, type, 0, 0);
        sv_hostlink_maintenance_platform()->set_periodic_suppressed(false);
        break;

    case USB_OTA_BIN_TYPE_OTA_STATUS: {
        usb_ota_session_runtime_status_t status;
        get_status(&status);
        uint8_t reply[40];
        emit_result(reply, sv_maintenance_status(reply, sizeof(reply), frame,
                    status.active, status.finished, status.written, status.expected_size, status.partition));
        break;
    }

    case USB_OTA_BIN_TYPE_IMAGE_BEGIN:
        if(payload_len != 4U) {
            bin_err(seq, type, ESP_ERR_INVALID_SIZE, "image begin requires crc32 payload");
            break;
        }
        if(sv_hostlink_maintenance_platform()->image_begin((size_t)arg0,
                                         (uint32_t)payload[0] |
                                         ((uint32_t)payload[1] << 8) |
                                         ((uint32_t)payload[2] << 16) |
                                         ((uint32_t)payload[3] << 24))) {
            bin_ack(seq, type, arg0, payload_len);
        } else {
            bin_err(seq, type, ESP_ERR_INVALID_SIZE, "image begin failed");
        }
        break;

    case USB_OTA_BIN_TYPE_IMAGE_DATA:
        if(payload_len > 0U && sv_hostlink_maintenance_platform()->image_write((size_t)arg0, payload, payload_len)) {
            bin_ack(seq, type, arg0, payload_len);
        } else {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "image data rejected");
        }
        break;

    case USB_OTA_BIN_TYPE_IMAGE_SHOW:
        if(payload_len == 0U && sv_hostlink_maintenance_platform()->image_commit()) {
            bin_ack(seq, type, USB_DEBUG_IMAGE_BYTE_COUNT, 0);
        } else {
            bin_err(seq, type, ESP_ERR_INVALID_CRC, "image commit failed");
        }
        break;

    case USB_OTA_BIN_TYPE_IMAGE_CLEAR:
        if(payload_len == 0U && sv_hostlink_maintenance_platform()->image_clear()) {
            bin_ack(seq, type, 0, 0);
        } else {
            bin_err(seq, type, ESP_ERR_INVALID_STATE, "image clear failed");
        }
        break;

    case USB_OTA_BIN_TYPE_IMAGE_ABORT:
        sv_hostlink_maintenance_platform()->image_abort();
        bin_ack(seq, type, 0, 0);
        break;

    case USB_OTA_BIN_TYPE_IMAGE_STATUS: {
        bool receiving = false;
        bool visible = false;
        size_t written = 0;
        sv_hostlink_maintenance_platform()->image_status(&receiving, &visible, &written);
        if(arg0 || payload_len) {
            bin_err(seq, type, ESP_ERR_INVALID_ARG, "unexpected status arguments");
            break;
        }
        uint8_t body[14];
        sv_maintenance_header(body, 0x87, frame);
        body[4] = receiving;
        body[5] = visible;
        slashvibe_hostlink_write_le32(body+6, (uint32_t)written);
        slashvibe_hostlink_write_le32(body+10, USB_DEBUG_IMAGE_BYTE_COUNT);
        emit_result(body, sizeof(body));
        break;
    }

    default:
        bin_err(seq, type, ESP_ERR_NOT_SUPPORTED, "unsupported frame type");
        break;
    }
}

void usb_ota_binary_adapter_receive(const uint8_t *body, size_t size)
{
    usb_ota_bin_frame_t request;
    s_request_generation = usb_cdc_runtime_connection_generation();
    if(!sv_maintenance_decode(body, size, &request)) return;
    if(request.type >= USB_OTA_BIN_TYPE_OTA_END && request.type <= USB_OTA_BIN_TYPE_OTA_STATUS &&
       (request.arg0 || request.payload_len)) {
        bin_err(request.seq, request.type, ESP_ERR_INVALID_ARG, "unexpected END/ABORT/STATUS arguments");
        return;
    }
    bin_process_frame(&request, NULL);
}

void usb_ota_binary_adapter_timeout(void)
{
    if(s_active_sequence && s_active_generation == usb_cdc_runtime_connection_generation()) {
        s_request_generation = s_active_generation;
        bin_err(s_active_sequence, s_active_operation, ESP_ERR_TIMEOUT, "OTA write stalled");
    }
    s_active_sequence = 0;
}

void usb_ota_binary_adapter_reset(void)
{
    s_active_sequence = 0;
    sv_hostlink_maintenance_platform()->image_abort();
}

void usb_ota_binary_adapter_set_recovery_only(bool recovery_only)
{
    s_recovery_only = recovery_only;
}

bool usb_ota_binary_adapter_try_enable_hostlink(void)
{
    if(usb_ota_session_runtime_is_active() || slashvibe_mic_ota_active()) return false;
    usb_ota_binary_adapter_reset();
    s_recovery_only = false;
    return true;
}
