/* Test both production bridges and address 5 encoding with shared transactions.
 * TX uses asynchronous callbacks. RX reads its queue synchronously. */
#include "bsp/mic_tx_usb.h"
#include "hostlink/usb_frame_tx.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_mic_ota_channel.h"
#include "slashvibe_mic_ota_timeouts.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "sv_hostlink_maintenance.h"
#include "usb_ota_session_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { TX = 2, RX = 3 };
enum { BEGIN = 1, DATA, END, ABORT, QUERY };
enum { RUNNING = 0, READY = 2, RECEIVING = 3, VERIFYING = 4, REBOOT_PENDING = 6 };
static const uint8_t s_image[] = {0xa1, 0xb2, 0xc3};
static uint8_t s_target, s_op;
static uint32_t s_revision, s_generation = 1;
static int64_t s_now;
static uint16_t s_seq, s_uart_seq;
static bool s_claimed, s_stale, s_timeout, s_disconnect;
static uint16_t s_chunk = 192;
static slashvibe_tx_usb_ota_status_cb_t s_callback;
static uint32_t s_request, s_status_generation;
static slashvibe_tx_usb_ota_status_t s_status, s_cached_tx_status;
static unsigned s_writes, s_acks, s_errors, s_progress, s_verifying;
static uint32_t s_id;
static struct {
    uint32_t id, revision;
    bool end_sent;
    unsigned count;
} s_query;

int64_t esp_timer_get_time(void)
{
    return s_now;
}

uint32_t usb_cdc_runtime_connection_generation(void)
{
    return s_generation;
}

bool usb_ota_session_runtime_is_active(void)
{
    return false;
}

const sv_hostlink_maintenance_platform_t *sv_hostlink_maintenance_platform(void)
{
    static const sv_hostlink_maintenance_platform_t platform = {
        .controller_command_active = usb_ota_session_runtime_is_active,
    };
    return &platform;
}

uint32_t sv_hostlink_maintenance_display_begin(uint8_t target, size_t expected, uint32_t revision)
{
    assert(s_op == BEGIN && target == s_target && expected == sizeof(s_image));
    assert(revision == s_revision);
    return ++s_id;
}

void sv_hostlink_maintenance_display_progress(uint32_t id, size_t written)
{
    assert(s_op == DATA && id == s_id && written == sizeof(s_image));
    ++s_progress;
}

void sv_hostlink_maintenance_display_verifying(uint32_t id)
{
    assert(s_op == END && id == s_id && s_status.state == REBOOT_PENDING);
    ++s_verifying;
}

void sv_hostlink_maintenance_display_query(uint32_t id, uint32_t revision, bool end_sent)
{
    if (s_op != QUERY) {
        assert(s_op == END && !revision && !end_sent);
        return; /* Disconnect only resets the elapsed stability window. */
    }
    s_query.id = id;
    s_query.revision = revision;
    s_query.end_sent = end_sent;
    ++s_query.count;
}

static uint8_t request_type(void)
{
    return (s_target == TX ? USB_OTA_BIN_TYPE_TX_OTA_BEGIN : USB_OTA_BIN_TYPE_RX_OTA_BEGIN)
           + s_op - BEGIN;
}

esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
    uint32_t generation, uint32_t timeout, uint32_t (*current)(void))
{
    const uint8_t *p = body;
    assert(timeout && address == SV_USB_MAINTENANCE);
    if (generation != current()) {
        assert(s_disconnect);
        return ESP_ERR_INVALID_STATE;
    }
    assert(size >= 4 && p[1] == request_type() && slashvibe_hostlink_read_le16(p + 2) == s_seq);
    if (p[0] == 0x84) {
        assert(size == 16 && p[4] == s_status.state && p[5] == s_status.detail);
        assert(slashvibe_hostlink_read_le32(p + 12) == s_status.current_revision);
        if (s_disconnect) {
            ++s_generation;
        }
    } else if (p[0] == 0x80) {
        assert(size == 10 && slashvibe_hostlink_read_le32(p + 4) == s_status.next_offset);
        ++s_acks;
    } else {
        assert(p[0] == 0x81);
        ++s_errors;
    }
    return ESP_OK;
}

void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *out)
{
    *out = (slashvibe_ac710_pair_runtime_status_t){0};
}

esp_err_t slashvibe_tx_usb_runtime_init(void)
{
    return ESP_OK;
}

void slashvibe_tx_usb_runtime_get_status(slashvibe_tx_usb_runtime_status_t *out)
{
    *out = (slashvibe_tx_usb_runtime_status_t){0};
    out->session.ota = s_cached_tx_status;
}

void slashvibe_tx_usb_runtime_set_ota_status_callback(slashvibe_tx_usb_ota_status_cb_t cb, void *ctx)
{
    assert(cb && !ctx);
    s_callback = cb;
}

esp_err_t slashvibe_tx_usb_runtime_send_ota_tracked(const uint8_t *data, uint16_t len, uint32_t *id)
{
    assert(s_target == TX && len && data[0] == s_op);
    *id = ++s_request;
    ++s_writes;
    return ESP_OK;
}

bool slashvibe_mic_ota_active(void)
{
    return s_claimed;
}

bool slashvibe_mic_ota_claim(void)
{
    assert(!s_claimed);
    s_claimed = true;
    return true;
}

void slashvibe_mic_ota_release(void)
{
    s_claimed = false;
}

esp_err_t slashvibe_mic_ota_send(uint16_t seq, const uint8_t *data, uint16_t len)
{
    assert(s_target == RX && s_claimed && seq && len && data[0] == s_op);
    s_uart_seq = seq;
    s_stale = true;
    ++s_writes;
    return ESP_OK;
}

esp_err_t slashvibe_mic_ota_take(slashvibe_mic_ota_record_t *record, uint32_t timeout)
{
    assert(timeout > 0 && s_claimed);
    s_now += timeout * 1000;
    if (s_timeout) {
        return ESP_ERR_TIMEOUT;
    }
    /* Inject a plausible success reply with a stale sequence before each matching reply. */
    *record = (slashvibe_mic_ota_record_t){
        .sequence = s_uart_seq - s_stale, .payload = {0x80, 0, 0, 0, 0, 0, 0, 192},
    };
    slashvibe_hostlink_write_le32(record->payload + 9, s_revision);
    if (!s_stale) {
        record->payload[1] = s_status.state;
        record->payload[2] = s_status.detail;
        slashvibe_hostlink_write_le32(record->payload + 3, s_status.next_offset);
        slashvibe_hostlink_write_le32(record->payload + 9, s_status.current_revision);
    }
    s_stale = false;
    return ESP_OK;
}

static void deliver_tx(void)
{
    if (s_timeout) {
        s_now += 10000000;
        slashvibe_tx_usb_ota_bridge_poll();
    }
    /* Neither a stale snapshot nor a late reply to an earlier request can advance the display. */
    slashvibe_tx_usb_ota_status_t stale = {
        .valid = true, .generation = s_status_generation, .current_revision = s_revision,
        .max_chunk = 192,
    };
    s_callback(&stale, s_request, NULL);
    stale.generation++;
    s_callback(&stale, s_request - 1, NULL);
    assert(!s_query.count && !s_acks);
    s_status.generation = ++s_status_generation;
    s_cached_tx_status = s_status;
    s_callback(&s_status, s_request, NULL);
}

static void command(uint8_t op, uint8_t state, uint32_t offset, uint32_t revision, uint8_t detail)
{
    s_op = op;
    uint8_t metadata[14] = {0x34, 0x12};
    slashvibe_hostlink_write_le32(metadata + 2, s_revision);
    memcpy(metadata + 6, s_target == TX ? "AC710TX" : "AC710RX", 8);
    const usb_ota_bin_frame_t frame = {
        .type = request_type(), .seq = ++s_seq, .arg0 = op == BEGIN ? sizeof(s_image) : 0,
        .payload = op == BEGIN ? metadata : s_image,
        .payload_len = op == BEGIN ? sizeof(metadata) : op == DATA ? sizeof(s_image) : 0,
    };
    s_status = (slashvibe_tx_usb_ota_status_t){
        .valid = true, .state = state, .detail = detail, .next_offset = offset,
        .current_revision = revision, .max_chunk = s_chunk,
    };
    s_writes = s_acks = s_errors = s_query.count = 0;
    assert(slashvibe_rx_uart_ota_bridge_process(&frame, s_generation) == (s_target == RX));
    assert(slashvibe_tx_usb_ota_bridge_process(&frame, s_generation) == (s_target == TX));
    if (s_target == TX) {
        if (op == QUERY && !s_id) {
            /* A version probe owns the bridge while pending, but not dock events. */
            assert(slashvibe_tx_usb_ota_bridge_is_active());
            assert(!slashvibe_tx_usb_ota_bridge_has_recent_activity());
        } else if (op != QUERY) {
            assert(slashvibe_tx_usb_ota_bridge_has_recent_activity());
        }
        deliver_tx();
    }
    /* TX returns STATUS + ERR for BUSY. RX returns STATUS + ACK for a valid QUERY. */
    const bool error = s_timeout || (s_target == TX && state >= 0x80);
    assert(s_writes == 1 && s_acks == !(error || s_disconnect) && s_errors == error);
}

static void transfer(bool lose_end)
{
    const uint32_t previous = s_id;
    s_progress = s_verifying = 0;
    command(BEGIN, READY, 0, s_revision - 1, 0);
    command(DATA, RECEIVING, sizeof(s_image), s_revision - 1, 0);
    s_timeout = lose_end;
    command(END, REBOOT_PENDING, sizeof(s_image), s_revision - 1, 0);
    s_timeout = false;
    assert(s_id == previous + 1 && s_progress == 1 && s_verifying == !lose_end);
    if (lose_end) {
        ++s_generation;
        slashvibe_rx_uart_ota_bridge_disconnect();
        slashvibe_tx_usb_ota_bridge_disconnect();
    }
}

static void check_target(uint8_t target, uint32_t revision)
{
    s_target = target;
    s_revision = revision;
    command(QUERY, RUNNING, 0, revision, 0);
    assert(!s_query.count); /* Without a BEGIN, this target cannot inherit another display generation. */
    transfer(false);
    /* BUSY during a trial boot cannot confirm success, even with the expected revision. */
    command(QUERY, 0x80, 0, revision, 0x06);
    assert(s_query.count == 1 && s_query.end_sent && !s_query.revision);
    command(QUERY, VERIFYING, sizeof(s_image), revision, 0);
    assert(s_query.count == 1 && s_query.id == s_id && !s_query.revision);
    command(QUERY, RUNNING, 1, revision, 0);
    assert(s_query.count == 1 && !s_query.revision);
    command(QUERY, RUNNING, 0, revision, 0);
    assert(s_query.count == 1 && s_query.id == s_id && s_query.revision == revision);
    assert(s_query.end_sent);
    /* After clearing the pending END, keep comparing the running revision against
     * the same display generation throughout the confirmation window. */
    command(QUERY, RUNNING, 0, revision, 0);
    assert(s_query.count == 1 && s_query.id == s_id && s_query.revision == revision);
    assert(!s_query.end_sent);

    transfer(true);
    command(QUERY, RUNNING, 0, revision, 0);
    assert(s_query.count == 1 && s_query.id == s_id && s_query.revision == revision);
    assert(s_query.end_sent);

    /* A disconnect during the first reconciliation reply must not strand the display
     * in RECEIVING. Only the next connection may start its confirmation window. */
    transfer(true);
    s_disconnect = true;
    command(QUERY, RUNNING, 0, revision, 0);
    s_disconnect = false;
    assert(!s_query.count);
    if (target == TX) {
        slashvibe_tx_usb_ota_bridge_disconnect();
    } else {
        slashvibe_rx_uart_ota_bridge_disconnect();
    }
    command(QUERY, RUNNING, 0, revision, 0);
    assert(s_query.count == 1 && s_query.id == s_id && s_query.revision == revision);
    assert(s_query.end_sent);
    command(QUERY, RUNNING, 0, revision, 0);
    assert(s_query.count == 1 && !s_query.end_sent);

    transfer(false);
    command(QUERY, RUNNING, 0, revision - 1, 0);
    assert(s_query.count == 1 && s_query.id == s_id && s_query.revision == revision - 1);
    assert(s_query.end_sent);

    transfer(false);
    command(QUERY, RUNNING, 0, revision, 1);
    assert(s_query.count == 1 && s_query.id == s_id && !s_query.revision);
    if (target == TX) {
        transfer(false);
        s_chunk = 191;
        command(QUERY, RUNNING, 0, revision, 0);
        assert(s_query.count == 1 && !s_query.revision);
        s_chunk = 192;
    }

    /* If CDC reconnects while sending STATUS, the old request cannot update the display. */
    transfer(false);
    s_disconnect = true;
    command(QUERY, RUNNING, 0, revision, 0);
    s_disconnect = false;
    assert(!s_query.count);

    command(BEGIN, READY, 0, revision - 1, 0);
    command(ABORT, RUNNING, 0, revision, 0);
    command(QUERY, RUNNING, 0, revision, 0);
    assert(!s_query.count || !s_query.end_sent);
    assert(!slashvibe_tx_usb_ota_bridge_is_active() && !slashvibe_rx_uart_ota_bridge_is_active());
}

static void check_tx_dock_activity(void)
{
    const int64_t silence_us =
        (int64_t)(SV_MIC_OTA_END_TIMEOUT_MS + SV_MIC_OTA_HOST_MARGIN_MS) * 1000;
    command(BEGIN, READY, 0, s_revision - 1, 0);
    command(DATA, RECEIVING, sizeof(s_image), s_revision - 1, 0);
    s_now += silence_us - 1;
    assert(slashvibe_tx_usb_ota_bridge_has_recent_activity());
    /* A fresh status extends the pause, even when it came from a QUERY. */
    command(QUERY, RECEIVING, sizeof(s_image), s_revision - 1, 0);
    s_now += silence_us - 1;
    assert(slashvibe_tx_usb_ota_bridge_has_recent_activity());
    /* An interrupted transfer leaves a cached RECEIVING status indefinitely. */
    ++s_now;
    assert(slashvibe_tx_usb_ota_bridge_is_active());
    assert(!slashvibe_tx_usb_ota_bridge_has_recent_activity());
    command(QUERY, SLASHVIBE_TX_USB_OTA_STATE_BUSY, 0, s_revision - 1, 0);
    assert(slashvibe_tx_usb_ota_bridge_has_recent_activity());
    command(ABORT, RUNNING, 0, s_revision - 1, 0);
    assert(!slashvibe_tx_usb_ota_bridge_has_recent_activity());

    /* Expiring the dock pause must not allow a second END after disconnect. */
    transfer(true);
    s_now += silence_us;
    assert(!slashvibe_tx_usb_ota_bridge_has_recent_activity());
    const usb_ota_bin_frame_t end = {.type = request_type(), .seq = ++s_seq};
    const unsigned writes = s_writes, errors = s_errors;
    assert(slashvibe_tx_usb_ota_bridge_process(&end, s_generation));
    assert(s_writes == writes && s_errors == errors + 1);
    command(QUERY, RUNNING, 0, s_revision, 0);
    assert(s_query.end_sent && !slashvibe_tx_usb_ota_bridge_is_active());
    puts("PASS TX dock: version probe, interrupted update, fresh status and END interlock");
}

int main(void)
{
    slashvibe_tx_usb_ota_bridge_init();
    check_target(TX, 0x01010083);
    check_tx_dock_activity();
    check_target(RX, 0x0100002e);
    puts("PASS controller OTA: TX/RX replies, display IDs, timeout, reconnect and abort");
    return 0;
}
