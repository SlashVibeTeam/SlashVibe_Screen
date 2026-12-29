#include "sv_hostlink_maintenance.h"
#include "slashvibe_rx_uart_ota_bridge.h"

#include "hostlink/bridge_reply.h"
#include <string.h>
#include "esp_timer.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_mic_ota_channel.h"
#include "slashvibe_mic_ota_timeouts.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "bsp/mic_tx_usb.h"
#include "usb_ota_session_runtime.h"

/* Payload/state ABI follows AC710TX bcbd882d5f20643cb7c28b6e1615c1a5f762cd57.
 * The single CDC reader calls this bounded stop-and-wait adapter. UART RX stays
 * in MicControl's task; no second reader and no blocking work in a critical section. */
enum { RUNNING, ENTERING, READY, RECEIVING, VERIFYING, BURNING, REBOOT_PENDING, ABORTING };
enum { BEGIN = 1, DATA, END, ABORT, QUERY, STATUS = 0x80 };
#define RX_IMAGE_MAX 0xFB000u
static bool s_session;
static bool s_end_sent;
static uint32_t s_size;
static uint32_t s_offset;
static uint16_t s_sequence;
/* Retain this across CDC reconnects so a new QUERY can reconcile an earlier END. */
static uint32_t s_display_id;
/* A disconnect during STATUS can leave the display waiting after END was reconciled. */
static bool s_display_end_pending;

bool slashvibe_rx_uart_ota_bridge_is_active(void)
{
    return s_end_sent || slashvibe_mic_ota_active();
}

void slashvibe_rx_uart_ota_bridge_disconnect(void)
{
    if(s_session) slashvibe_mic_ota_release();
    s_session = false;
    sv_hostlink_maintenance_display_query(s_display_id, 0, false);
    /* A committed END can still reboot the RX after the host disconnects. */
}

static uint16_t read16(const uint8_t *p) { return p[0] | ((uint16_t)p[1] << 8); }
static uint32_t read32(const uint8_t *p)
{ return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void write32(uint8_t *p, uint32_t v)
{ for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (i * 8)); }
static bool other_owner(void)
{
    slashvibe_ac710_pair_runtime_status_t pair = {0};
    slashvibe_tx_usb_runtime_status_t tx = {0};
    slashvibe_ac710_pair_runtime_get_status(&pair);
    slashvibe_tx_usb_runtime_get_status(&tx);
    return usb_ota_session_runtime_is_active() || pair.active || tx.pair_active ||
        tx.session.shipping.maintenance_blocked ||
        slashvibe_tx_usb_ota_bridge_is_active();
}

bool slashvibe_rx_uart_ota_bridge_process(const usb_ota_bin_frame_t *f, uint32_t generation)
{
    if (!f || f->type < USB_OTA_BIN_TYPE_RX_OTA_BEGIN ||
        f->type > USB_OTA_BIN_TYPE_RX_OTA_QUERY) return false;
    const sv_bridge_origin_t origin = sv_bridge_origin(f, generation);
    if (!slashvibe_mic_ota_active()) s_session = false;
    const uint8_t op = f->type - USB_OTA_BIN_TYPE_RX_OTA_BEGIN + BEGIN;
    uint8_t payload[197] = {op};
    uint16_t length = 1;
    uint32_t expected = s_offset;
    if (f->payload_len && !f->payload) { sv_bridge_error(&origin, ESP_FAIL, "missing payload"); return true; }
    switch (op) {
    case BEGIN:
        if (s_session || s_end_sent) { sv_bridge_error(&origin, ESP_FAIL, "query RX before a new BEGIN"); return true; }
        if (f->payload_len != 14 || memcmp(f->payload + 6, "AC710RX\0", 8) ||
            !f->arg0 || f->arg0 > RX_IMAGE_MAX || !read32(f->payload + 2)) {
            sv_bridge_error(&origin, ESP_FAIL, "invalid RX manifest metadata or bank capacity"); return true;
        }
        write32(payload + 1, f->arg0);
        memcpy(payload + 5, f->payload, 2);
        memcpy(payload + 7, f->payload + 6, 8);
        memcpy(payload + 15, f->payload + 2, 4);
        length = 19; expected = 0;
        break;
    case DATA:
        if (!s_session || s_end_sent || !f->payload_len || f->payload_len > 192 ||
            f->arg0 > s_size || f->payload_len > s_size - f->arg0 ||
            (f->arg0 != s_offset && f->arg0 + f->payload_len != s_offset)) {
            sv_bridge_error(&origin, ESP_FAIL, "DATA requires current session and sequential offset"); return true;
        }
        expected = f->arg0 + f->payload_len;
        write32(payload + 1, f->arg0);
        memcpy(payload + 5, f->payload, f->payload_len);
        length = 5 + f->payload_len;
        break;
    default:
        if (f->payload_len || f->arg0) { sv_bridge_error(&origin, ESP_FAIL, "command metadata must be empty"); return true; }
        if (op == END && (!s_session || s_end_sent || s_offset != s_size)) {
            sv_bridge_error(&origin, ESP_FAIL, "END requires complete image and may only be sent once"); return true;
        }
        if (op == ABORT && s_end_sent) { sv_bridge_error(&origin, ESP_FAIL, "END outcome uncertain; QUERY only"); return true; }
        break;
    }
    if (other_owner()) { sv_bridge_error(&origin, ESP_FAIL, "P4 OTA, TX OTA or pairing owns maintenance"); return true; }
    const bool temporary = !s_session;
    if (temporary && !s_end_sent &&
        sv_hostlink_maintenance_platform()->controller_command_active()) {
        sv_bridge_error(&origin, ESP_FAIL, "Hall exchange owns maintenance"); return true;
    }
    if (temporary && !slashvibe_mic_ota_claim()) {
        sv_bridge_error(&origin, ESP_FAIL, "RX UART unavailable or maintenance lease busy"); return true;
    }
    /* Close the start-vs-pair race after publishing the UART lease. The pair
     * worker also checks it before touching either device. */
    if (other_owner()) {
        if (temporary) slashvibe_mic_ota_release();
        sv_bridge_error(&origin, ESP_FAIL, "maintenance owner changed"); return true;
    }
    if (op == BEGIN) {
        s_session = true;
        s_size = f->arg0;
        s_offset = 0;
        s_display_end_pending = false;
        s_display_id = sv_hostlink_maintenance_display_begin(3, s_size, read32(f->payload + 2));
    }
    if (op == END) {
        s_end_sent = true;
        s_display_end_pending = true;
    }
    if (++s_sequence == 0) ++s_sequence;
    const uint16_t sequence = s_sequence;
    const uint64_t timeout_us = slashvibe_mic_ota_request_timeout_us(op);
    const uint64_t deadline = (uint64_t)esp_timer_get_time() + timeout_us;
    if (slashvibe_mic_ota_send(sequence, payload, length) != ESP_OK) {
        sv_bridge_error(&origin, ESP_FAIL, "RX UART send failed; outcome requires QUERY");
        if (temporary && op != BEGIN) slashvibe_mic_ota_release();
        return true;
    }
    bool completed = false;
    while ((uint64_t)esp_timer_get_time() < deadline) {
        if(!sv_bridge_current(&origin)) {
            slashvibe_mic_ota_release();
            s_session = false;
            return true;
        }
        slashvibe_mic_ota_record_t record;
        const esp_err_t result = slashvibe_mic_ota_take(&record, 50);
        if (result == ESP_ERR_TIMEOUT) continue;
        if (result != ESP_OK) {
            /* Reacquire a fresh receive queue on the next QUERY. Keep the
             * END latch: resetting transport must never permit a second END. */
            slashvibe_mic_ota_release();
            s_session = false;
            sv_bridge_error(&origin, ESP_FAIL, "RX status queue or UART fault"); completed = true; break;
        }
        if (record.sequence != sequence) continue;
        const uint8_t *p = record.payload;
        const uint8_t state = p[1];
        const uint32_t offset = read32(p + 3);
        const uint16_t chunk = read16(p + 7);
        if (p[0] != STATUS || chunk != 192 || offset > RX_IMAGE_MAX ||
            !read32(p + 9) || (state > ABORTING && (state < 0x80 || state > 0x87))) {
            sv_bridge_error(&origin, ESP_FAIL, "malformed RX status"); completed = true; break;
        }
        sv_bridge_status(&origin, state, p[2], offset, chunk, read32(p + 9));
        bool accepted = op == QUERY ||
            (op == BEGIN && state == READY && offset == 0) ||
            (op == DATA && state == RECEIVING && offset == expected) ||
            (op == END && state == REBOOT_PENDING && offset == s_size) ||
            (op == ABORT && (state == RUNNING || state == ABORTING));
        if (accepted) {
            if (op == DATA) {
                s_offset = expected;
            }
            if (s_display_id && sv_bridge_current(&origin)) {
                if (op == DATA) {
                    sv_hostlink_maintenance_display_progress(s_display_id, s_offset);
                } else if (op == END) {
                    sv_hostlink_maintenance_display_verifying(s_display_id);
                } else if (op == QUERY) {
                    const bool running = state == RUNNING && p[2] == 0 && offset == 0;
                    sv_hostlink_maintenance_display_query(s_display_id,
                        running ? read32(p + 9) : 0, s_end_sent || s_display_end_pending);
                    s_display_end_pending = false;
                }
            }
            if (op == ABORT || (op == QUERY && state == RUNNING && offset == 0)) {
                s_session = false; s_end_sent = false;
            }
            sv_bridge_ack(&origin, offset);
            completed = true; break;
        }
        const bool intermediate =
            (op == BEGIN && state == ENTERING && offset == 0) ||
            (op == DATA && (state == 0x80 || state == RECEIVING) && offset == f->arg0) ||
            (op == END && (state == VERIFYING || state == BURNING) && offset == s_size);
        if (!intermediate) {
            sv_bridge_error(&origin, ESP_FAIL, "RX rejected request or returned unexpected state/offset");
            completed = true; break;
        }
    }
    if (!completed) sv_bridge_error(&origin, ESP_FAIL, "RX response timeout; END must not be replayed");
    if (!s_session) slashvibe_mic_ota_release();
    return true;
}
