#include "recovery_protocol.h"
#include "recovery_ctl1.h"
#include "recovery_display.h"
#include "recovery_usb.h"
#include "hostlink/maintenance_frame.h"
#include "hostlink/usb_frame_tx.h"
#include "usb_ota_session_runtime.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static uint32_t s_binding;
static uint16_t s_write_sequence;
static uint8_t s_write_type;
static bool s_restart_requested;
static TickType_t s_restart_requested_at;

static void emit(uint8_t address, const void *bytes, size_t size)
{
    esp_err_t err = size ? sv_usb_frame_write_bound(address, bytes, size, s_binding, 250,
                               slashvibe_recovery_usb_generation) : ESP_ERR_INVALID_SIZE;
    if(err != ESP_OK) ESP_LOGW("recovery", "USB reply failed: %s", esp_err_to_name(err));
}

static void reject(const usb_ota_bin_frame_t *req, esp_err_t err, const char *detail)
{
    uint8_t body[96];
    emit(SV_USB_MAINTENANCE, body, sv_maintenance_error(body, sizeof(body), req, err, detail));
}

static void maintenance(const uint8_t *data, size_t size)
{
    usb_ota_bin_frame_t req;
    if(!sv_maintenance_decode(data, size, &req)) return;
    uint32_t arg = req.arg0;
    uint8_t body[40];
    usb_ota_session_runtime_status_t status = {0};
    if(req.type >= USB_OTA_BIN_TYPE_OTA_END && req.type <= USB_OTA_BIN_TYPE_OTA_STATUS &&
       (arg || req.payload_len)) {
        reject(&req, ESP_ERR_INVALID_ARG, "unexpected arguments");
        return;
    }

    switch(req.type) {
    case USB_OTA_BIN_TYPE_HELLO:
        if(arg || req.payload_len) reject(&req, ESP_ERR_INVALID_ARG, "unexpected capability arguments");
        else emit(SV_USB_MAINTENANCE, body, sv_maintenance_capabilities(body, sizeof(body), &req, 1, NULL, NULL));
        return;
    case USB_OTA_BIN_TYPE_OTA_BEGIN:
        if(!arg || req.payload_len != 32) {
            reject(&req, ESP_ERR_INVALID_SIZE, "expected image size and SHA-256");
            return;
        }
        if(usb_ota_session_runtime_is_active() ||
           !usb_ota_session_runtime_begin(arg, req.payload, req.payload_len)) {
            reject(&req, ESP_ERR_INVALID_STATE, "begin rejected");
            return;
        }
        break;
    case USB_OTA_BIN_TYPE_OTA_DATA:
        if(!req.payload_len || !usb_ota_session_runtime_write_chunk(
                arg, req.payload, req.payload_len)) {
            reject(&req, ESP_FAIL, "write rejected");
            return;
        }
        break;
    case USB_OTA_BIN_TYPE_OTA_END:
        if(!usb_ota_session_runtime_finish()) {
            reject(&req, ESP_FAIL, "finish rejected");
            return;
        }
        s_write_sequence = 0;
        usb_ota_session_runtime_get_status(&status);
        emit(SV_USB_MAINTENANCE, body, sv_maintenance_ack(body, &req, status.written, 0));
        emit(SV_USB_MAINTENANCE, body, sv_maintenance_done(body, sizeof(body), &req,
                                                           status.written, status.partition));
        return;
    case USB_OTA_BIN_TYPE_OTA_ABORT:
        if(usb_ota_session_runtime_is_active()) usb_ota_session_runtime_abort_with_event();
        s_write_sequence = 0;
        break;
    case USB_OTA_BIN_TYPE_OTA_STATUS:
        usb_ota_session_runtime_get_status(&status);
        emit(SV_USB_MAINTENANCE, body, sv_maintenance_status(body, sizeof(body), &req,
            status.active, status.finished, status.written, status.expected_size, status.partition));
        return;
    default:
        reject(&req, ESP_ERR_NOT_SUPPORTED, "Screen OTA only");
        return;
    }
    if(req.type != USB_OTA_BIN_TYPE_OTA_ABORT) {
        s_write_sequence = req.seq;
        s_write_type = req.type;
    }
    emit(SV_USB_MAINTENANCE, body, sv_maintenance_ack(body, &req, arg, req.payload_len));
}

static bool command(const uint8_t *data, size_t size, const char *text)
{
    return size == strlen(text) && memcmp(data, text, size) == 0;
}

static void dispatch(uint8_t address, const uint8_t *data, size_t size, void *ctx)
{
    (void)ctx;
    if(s_binding != slashvibe_recovery_usb_generation()) return;
    if(address == SV_USB_CONTROL_MESSAGE) recovery_ctl1_receive(data, size);
    else if(address == SV_USB_MAINTENANCE) maintenance(data, size);
    else if(address == SV_USB_DEBUG) {
        if(command(data, size, "SVDBG:RESTART")) {
            if(usb_ota_session_runtime_is_active()) {
                const char busy[] = "SVDBG:RESTART ERROR OTA active";
                emit(address, busy, sizeof(busy) - 1);
                return;
            }
            emit(address, data, size);
            s_restart_requested_at = xTaskGetTickCount();
            s_restart_requested = true;
        } else if(command(data, size, "SVDBG:DISPLAY")) {
            char state[160];
            slashvibe_recovery_display_format_status(state, sizeof(state));
            emit(address, state, strlen(state));
        } else if(command(data, size, "SVDBG:DISPLAY TEST")) {
            slashvibe_recovery_display_show_test();
            emit(address, data, size);
        } else if(command(data, size, "SVDBG:DISPLAY READY")) {
            slashvibe_recovery_display_set_usb_ready();
            emit(address, data, size);
        }
    }
}

void slashvibe_recovery_protocol_reset(uint32_t generation)
{
    if(usb_ota_session_runtime_is_active()) usb_ota_session_runtime_abort_with_event();
    s_write_sequence = 0;
    sv_usb_hdlc_reset();
    recovery_ctl1_reset();
    s_binding = generation;
}

void slashvibe_recovery_protocol_init(void)
{
    s_restart_requested = false;
    slashvibe_recovery_protocol_reset(slashvibe_recovery_usb_generation());
    usb_ota_session_runtime_report_boot_state();
}

void slashvibe_recovery_protocol_consume(const uint8_t *data, size_t size, uint32_t generation)
{
    if(generation != s_binding || generation != slashvibe_recovery_usb_generation()) return;
    sv_usb_hdlc_receive(data, size, dispatch, NULL);
}

void slashvibe_recovery_protocol_poll(void)
{
    recovery_ctl1_poll();
    if(usb_ota_session_runtime_abort_if_timed_out() && s_write_sequence) {
        usb_ota_bin_frame_t req = {.seq = s_write_sequence, .type = s_write_type};
        reject(&req, ESP_ERR_TIMEOUT, "OTA write stalled");
        s_write_sequence = 0;
    }
    if(s_restart_requested &&
       xTaskGetTickCount() - s_restart_requested_at >= pdMS_TO_TICKS(100)) esp_restart();
}
