#include "slashvibe_tx_usb_session.h"

#include <limits.h>
#include <string.h>

typedef struct {
    slashvibe_tx_usb_session_t *session;
    uint64_t now_us;
} feed_context_t;

static uint16_t next_nonzero_u16(uint16_t value)
{
    value = (uint16_t)(value + 1u);
    return value == 0u ? 1u : value;
}

static uint8_t next_nonzero_u8(uint8_t value)
{
    value = (uint8_t)(value + 1u);
    return value == 0u ? 1u : value;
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

bool slashvibe_tx_usb_session_encode_control(slashvibe_tx_usb_session_t *session,
    const slashvibe_tx_usb_control_frame_t *request, uint8_t *wire, size_t capacity,
    size_t *length)
{
    if (!session || !request || !session->ac710_compat || !session->status.protocol_ready ||
        !session->status.enumerated || session->control.sequence ||
        !slashvibe_tx_usb_control_valid(request)) {
        return false;
    }
    const uint8_t *payload = request->payload;
    const bool ping = payload[0] == SLASHVIBE_TX_USB_PING_REQUEST;
    if (ping && (session->status.ping_pending || session->control.guard_token)) {
        return false;
    }
    /* A separate counter keeps host-selected sequences away from OTA and pending requests. */
    const uint16_t last = session->control.last_extension_sequence;
    uint16_t sequence = request->sequence;
    if (!sequence) {
        sequence = next_nonzero_u16(!ping && last ? last : session->tx_wire_sequence);
    } else if (!ping && last && (sequence == last || (uint16_t)(sequence - last) >= 0x8000u)) {
        return false;
    }
    if (!slashvibe_aw_uart_control_frame_encode(sequence, payload, request->payload_length,
                                               wire, capacity, length)) {
        return false;
    }
    session->control.sequence = sequence;
    session->control.reply = (slashvibe_tx_usb_control_frame_t){0};
    session->control.ping = ping;
    if (ping) {
        if (!request->sequence) {
            session->tx_wire_sequence = sequence;
        }
        session->control.token = payload[1];
        session->control.guard_token = true;
    } else {
        session->control.last_extension_sequence = sequence;
    }
    return true;
}

/* Match PONG by token because TX assigns its sequence. Other commands echo the request
 * sequence. Passthrough replies do not advance the handshake or refresh the heartbeat. */
static bool take_control_reply(slashvibe_tx_usb_session_t *session,
                               const slashvibe_aw_uart_frame_t *frame)
{
    if (frame->channel != SLASHVIBE_AW_UART_CHANNEL_CONTROL ||
        !frame->payload_length || frame->payload_length > sizeof(session->control.reply.payload) ||
        !session->status.protocol_ready || !session->control.sequence ||
        session->control.reply.sequence) {
        return false;
    }
    const uint8_t *payload = frame->payload;
    if (session->control.ping) {
        if (frame->payload_length != SLASHVIBE_AW_UART_PAYLOAD_SIZE ||
            payload[0] != SLASHVIBE_TX_USB_PING_REPLY ||
            payload[1] != session->control.token ||
            payload[2] != SLASHVIBE_TX_USB_PING_MAGIC_0 ||
            payload[3] != SLASHVIBE_TX_USB_PING_MAGIC_1) {
            return false;
        }
        session->control.guard_token = false;
    } else if (frame->sequence != session->control.sequence ||
               payload[0] == SLASHVIBE_TX_USB_PING_REPLY ||
               payload[0] == SLASHVIBE_TX_USB_PING_REQUEST) {
        return false;
    }
    session->control.reply.sequence = frame->sequence;
    session->control.reply.payload_length = frame->payload_length;
    memcpy(session->control.reply.payload, payload, frame->payload_length);
    return true;
}

static void handle_tx_usb_frame(const slashvibe_aw_uart_frame_t *frame, void *context)
{
    feed_context_t *feed = context;
    slashvibe_tx_usb_session_t *session = feed->session;
    session->status.valid_frames++;

    /* Shipping responses echo the request sequence, not the unsolicited
     * stream sequence. They never refresh the PING watchdog. */
    if (frame->channel == SLASHVIBE_AW_UART_CHANNEL_SHIPPING) {
        slashvibe_tx_usb_ship_status_t *ship = &session->status.shipping;
        slashvibe_tx_usb_session_shipping_tick(session, feed->now_us);
        if (!session->ac710_compat || !session->status.protocol_ready ||
            !ship->pending || ship->outcome != SLASHVIBE_TX_USB_SHIP_WAITING ||
            frame->sequence != ship->sequence) return;
        if (frame->payload_length != 4u || frame->payload[0] != 0x81u ||
            frame->payload[1] > 2u || frame->payload[2] > 4u ||
            frame->payload[3] != 0u) {
            session->status.protocol_errors++;
            return;
        }
        ship->state = frame->payload[1];
        ship->result = frame->payload[2];
        /* OK with the wrong state cannot confirm a mutating operation. */
        if (ship->result == 0u &&
            ((ship->operation == SLASHVIBE_TX_USB_SHIP_ARM && ship->state != 1u) ||
             (ship->operation == SLASHVIBE_TX_USB_SHIP_CANCEL && ship->state != 0u))) {
            session->status.protocol_errors++;
            return;
        }
        ship->pending = false;
        ship->valid = true;
        ship->outcome = SLASHVIBE_TX_USB_SHIP_CONFIRMED;
        ship->maintenance_blocked = !(ship->result == 0u && ship->state == 0u &&
            ship->operation != SLASHVIBE_TX_USB_SHIP_ARM);
        ship->generation++;
        return;
    }

    /* A READ returns up to eight replies sharing its request sequence. Logs
     * neither advance the unsolicited sequence tracker nor postpone PING. */
    if (frame->channel == SLASHVIBE_AW_UART_CHANNEL_DEBUG_LOG) {
        if (!session->ac710_compat || !session->status.protocol_ready ||
            frame->payload_length != 13u || frame->payload[0] != 0x81u ||
            frame->payload[1] > 8u || (frame->payload[2] & ~3u) != 0u) {
            session->status.protocol_errors++;
        } else if (session->log_rx_count == 8u) {
            session->status.log_queue_drops++;
        } else {
            const bool requested = session->log_replies_left && frame->sequence == session->log_request_sequence &&
                                   feed->now_us < session->log_deadline_us;
            if(requested) {
                --session->log_replies_left;
                if(!(frame->payload[2] & 1u)) session->log_replies_left = 0u;
            }
#if !CONFIG_DEBUG_LOG_ENABLE
            if(!requested) return;
#endif
            const uint8_t tail = (session->log_rx_head + session->log_rx_count) % 8u;
            memcpy(session->log_rx[tail], frame->payload, 13u);
            session->log_rx_count++;
        }
        return;
    }

    const bool control_reply = take_control_reply(session, frame);
    /* Late, duplicate and out-of-order control replies must not advance the heartbeat sequence. */
    if (frame->channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL &&
        frame->payload[0] != SLASHVIBE_TX_USB_PING_REPLY) {
        if (!control_reply) {
            session->status.protocol_errors++;
        }
        return;
    }
    if (session->rx_wire_sequence_valid) {
        const uint16_t expected = next_nonzero_u16(session->rx_wire_sequence);
        if (frame->sequence != expected) session->status.sequence_gaps++;
    }
    session->rx_wire_sequence = frame->sequence;
    session->rx_wire_sequence_valid = true;
    if (control_reply) {
        return;
    }

    if (frame->channel == SLASHVIBE_AW_UART_CHANNEL_WIRED_PAIR) {
        if (!session->ac710_compat || !session->status.protocol_ready ||
            frame->payload_length != 8u) {
            session->status.protocol_errors++;
        } else if (session->pair_rx_count == 8u) {
            session->status.pair_queue_drops++;
        } else {
            const uint8_t tail = (uint8_t)((session->pair_rx_head +
                                          session->pair_rx_count) % 8u);
            memcpy(session->pair_rx[tail], frame->payload, 8u);
            session->pair_rx_count++;
            session->status.pair_frames++;
            /* Pair traffic must not postpone the existing ping heartbeat. */
        }
        return;
    }

    if (frame->channel == SLASHVIBE_AW_UART_CHANNEL_OTA) {
        /* Reject late replies before they can overwrite the cached status,
         * including when several frames arrive in one USB read. */
        if (session->ota_expected_sequence == 0u ||
            frame->sequence != session->ota_expected_sequence) return;
        if (frame->payload_length != SLASHVIBE_TX_USB_OTA_STATUS_PAYLOAD_SIZE ||
            frame->payload[0] != SLASHVIBE_TX_USB_OTA_OP_STATUS) {
            session->status.protocol_errors++;
            return;
        }
        session->status.ota.valid = true;
        session->status.ota.sequence = frame->sequence;
        session->status.ota.state = frame->payload[1];
        session->status.ota.detail = frame->payload[2];
        session->status.ota.next_offset = read_u32_le(frame->payload + 3u);
        session->status.ota.max_chunk = read_u16_le(frame->payload + 7u);
        session->status.ota.current_revision = read_u32_le(frame->payload + 9u);
        session->status.ota.generation++;
        session->status.ota_status_frames++;
        /* TX refreshes its maintenance watchdog only on PING. Frequent OTA
         * QUERY/status replies must not postpone PING after a reboot. */
        return;
    }

    if (frame->channel != SLASHVIBE_AW_UART_CHANNEL_CONTROL ||
        frame->payload_length != SLASHVIBE_AW_UART_PAYLOAD_SIZE ||
        frame->payload[0] != SLASHVIBE_TX_USB_PING_REPLY ||
        frame->payload[2] != SLASHVIBE_TX_USB_PING_MAGIC_0 ||
        frame->payload[3] != SLASHVIBE_TX_USB_PING_MAGIC_1 ||
        !session->status.ping_pending ||
        frame->payload[1] != session->pending_inner_sequence) {
        session->status.protocol_errors++;
        return;
    }

    uint64_t elapsed = feed->now_us - session->pending_since_us;
    if (elapsed > UINT32_MAX) elapsed = UINT32_MAX;
    const uint32_t rtt = (uint32_t)elapsed;
    session->status.rtt_last_us = rtt;
    if (session->status.ping_replies == 0u || rtt < session->status.rtt_min_us) {
        session->status.rtt_min_us = rtt;
    }
    if (rtt > session->status.rtt_max_us) session->status.rtt_max_us = rtt;
    session->status.rtt_sum_us += rtt;
    session->status.ping_replies++;
    session->status.ping_pending = false;
    if (!session->control.sequence || !session->control.ping) {
        session->control.guard_token = false;
    }
    session->last_activity_us = feed->now_us;

    if (!session->status.protocol_ready) {
        session->handshake_replies++;
        if (session->handshake_replies >= SLASHVIBE_TX_USB_HANDSHAKE_REPLIES) {
            session->status.protocol_ready = true;
            session->status.state = SLASHVIBE_TX_USB_STATE_READY;
        }
    }
}

void slashvibe_tx_usb_session_init(slashvibe_tx_usb_session_t *session,
                                   bool enabled)
{
    if (session == NULL) return;
    memset(session, 0, sizeof(*session));
    slashvibe_aw_uart_parser_init(&session->parser);
    session->status.state = enabled ? SLASHVIBE_TX_USB_STATE_WAIT_POWER :
                                      SLASHVIBE_TX_USB_STATE_DISABLED;
}

static void invalidate_shipping(slashvibe_tx_usb_session_t *session)
{
    slashvibe_tx_usb_ship_status_t *ship = &session->status.shipping;
    if (ship->pending || ship->valid) {
        ship->pending = ship->valid = false;
        ship->outcome = SLASHVIBE_TX_USB_SHIP_DISCONNECTED;
        ship->generation++;
    }
}

static void reset_parser(slashvibe_tx_usb_session_t *session)
{
    memset(&session->control, 0, sizeof(session->control));
    session->ota_expected_sequence = 0u;
    invalidate_shipping(session);
    if (session->ac710_compat)
        slashvibe_aw_uart_parser_init_ac710_usb(&session->parser);
    else slashvibe_aw_uart_parser_init(&session->parser);
    session->pair_rx_head = session->pair_rx_count = 0u;
    session->log_rx_head = session->log_rx_count = 0u;
    session->log_replies_left = 0u;
}

bool slashvibe_tx_usb_session_take_log(slashvibe_tx_usb_session_t *session,
                                     uint8_t payload[13])
{
    if (session == NULL || payload == NULL || session->log_rx_count == 0u)
        return false;
    memcpy(payload, session->log_rx[session->log_rx_head], 13u);
    session->log_rx_head = (session->log_rx_head + 1u) % 8u;
    session->log_rx_count--;
    return true;
}

bool slashvibe_tx_usb_session_request_log(slashvibe_tx_usb_session_t *session, uint64_t now_us,
    uint8_t *wire, size_t capacity, size_t *wire_length)
{
    if (session == NULL || !session->ac710_compat ||
        !session->status.enumerated || !session->status.protocol_ready) return false;
    const uint16_t sequence = next_nonzero_u16(session->tx_wire_sequence);
    if (!slashvibe_aw_uart_log_read_encode(sequence, wire, capacity, wire_length))
        return false;
    session->log_request_sequence = sequence;
    session->log_replies_left = 8u;
    session->log_deadline_us = now_us + 1000000u;
    session->tx_wire_sequence = sequence;
    return true;
}

void slashvibe_tx_usb_session_set_ac710(slashvibe_tx_usb_session_t *session,
                                      bool enabled)
{
    if (session == NULL || session->status.enumerated) return;
    session->ac710_compat = enabled;
    reset_parser(session);
}

bool slashvibe_tx_usb_session_take_pair(slashvibe_tx_usb_session_t *session,
                                      uint8_t payload[8])
{
    if (session == NULL || payload == NULL || session->pair_rx_count == 0u)
        return false;
    memcpy(payload, session->pair_rx[session->pair_rx_head], 8u);
    session->pair_rx_head = (uint8_t)((session->pair_rx_head + 1u) % 8u);
    session->pair_rx_count--;
    return true;
}

bool slashvibe_tx_usb_session_encode_pair(slashvibe_tx_usb_session_t *session,
    const uint8_t payload[8], uint8_t wire[SLASHVIBE_AW_UART_PAIR_MAX_WIRE],
    size_t *wire_length)
{
    if (session == NULL || session->status.shipping.maintenance_blocked || !session->ac710_compat ||
        !session->status.enumerated || !session->status.protocol_ready) return false;
    const uint16_t sequence = next_nonzero_u16(session->tx_wire_sequence);
    if (!slashvibe_aw_uart_pair_frame_encode(sequence, payload, wire,
        SLASHVIBE_AW_UART_PAIR_MAX_WIRE, wire_length)) return false;
    session->tx_wire_sequence = sequence;
    return true;
}

bool slashvibe_tx_usb_session_request_shipping(slashvibe_tx_usb_session_t *session,
    uint8_t operation, uint64_t now_us)
{
    if (!SLASHVIBE_TX_USB_SHIPPING_SUPPORTED) {
        return false;
    }
    if (session == NULL || operation > SLASHVIBE_TX_USB_SHIP_CANCEL ||
        !session->ac710_compat || !session->status.protocol_ready ||
        !session->status.enumerated || !session->status.power_ready) return false;
    slashvibe_tx_usb_ship_status_t *ship = &session->status.shipping;
    if (ship->pending) return false;
    /* A timed-out ARM may already have persisted. Require QUERY/CANCEL,
     * never blindly replay it, including across a new USB connection. */
    if (operation == SLASHVIBE_TX_USB_SHIP_ARM && ship->maintenance_blocked &&
        !(ship->valid && ship->result == 0u && ship->state == 1u)) return false;
    const uint32_t generation = ship->generation + 1u;
    *ship = (slashvibe_tx_usb_ship_status_t){
        .outcome = SLASHVIBE_TX_USB_SHIP_QUEUED,
        .operation = operation, .state = UINT8_MAX, .result = UINT8_MAX,
        .generation = generation, .pending = true, .maintenance_blocked = true,
    };
    session->shipping_deadline_us = now_us + 2500000u;
    return true;
}

void slashvibe_tx_usb_session_shipping_tick(slashvibe_tx_usb_session_t *session,
    uint64_t now_us)
{
    if (session == NULL) return;
    slashvibe_tx_usb_ship_status_t *ship = &session->status.shipping;
    if (ship->pending && now_us >= session->shipping_deadline_us) {
        ship->pending = false;
        ship->valid = false;
        ship->outcome = SLASHVIBE_TX_USB_SHIP_TIMEOUT;
        ship->generation++;
    }
}

bool slashvibe_tx_usb_session_encode_shipping(slashvibe_tx_usb_session_t *session,
    uint64_t now_us, uint8_t *wire, size_t capacity, size_t *length)
{
    if (session == NULL) return false;
    slashvibe_tx_usb_session_shipping_tick(session, now_us);
    slashvibe_tx_usb_ship_status_t *ship = &session->status.shipping;
    if (!ship->pending || ship->outcome != SLASHVIBE_TX_USB_SHIP_QUEUED ||
        !session->status.protocol_ready || !session->status.enumerated) return false;
    const uint16_t sequence = next_nonzero_u16(session->tx_wire_sequence);
    const uint8_t payload[4] = {1u, ship->operation, 0xa5u, 0x5au};
    if (!slashvibe_aw_uart_shipping_frame_encode(sequence, payload, wire, capacity, length))
        return false;
    session->tx_wire_sequence = ship->sequence = sequence;
    ship->outcome = SLASHVIBE_TX_USB_SHIP_WAITING;
    /* Admission already bounds queue time. Do not extend that deadline. */
    if (session->shipping_deadline_us > now_us + 1500000u)
        session->shipping_deadline_us = now_us + 1500000u;
    return true;
}

void slashvibe_tx_usb_session_shipping_send_failed(slashvibe_tx_usb_session_t *session)
{
    if (session == NULL || !session->status.shipping.pending) return;
    session->status.shipping.pending = false;
    session->status.shipping.valid = false;
    session->status.shipping.outcome = SLASHVIBE_TX_USB_SHIP_SEND_FAILED;
    session->status.shipping.generation++;
}

void slashvibe_tx_usb_session_set_power(slashvibe_tx_usb_session_t *session,
                                        bool ready,
                                        bool fault)
{
    if (session == NULL || session->status.state == SLASHVIBE_TX_USB_STATE_DISABLED ||
        session->status.state == SLASHVIBE_TX_USB_STATE_STOPPED) return;
    if (fault || !ready) invalidate_shipping(session);
    if (fault) {
        if (session->status.state != SLASHVIBE_TX_USB_STATE_POWER_FAULT) {
            session->status.power_faults++;
        }
        session->status.power_ready = false;
        session->status.enumerated = false;
        session->status.protocol_ready = false;
        session->status.ping_pending = false;
        session->status.state = SLASHVIBE_TX_USB_STATE_POWER_FAULT;
        return;
    }
    session->status.power_ready = ready;
    if (!ready) {
        session->status.power_not_ready++;
        session->status.enumerated = false;
        session->status.protocol_ready = false;
        session->status.ping_pending = false;
        session->status.state = SLASHVIBE_TX_USB_STATE_WAIT_POWER;
    } else if (!session->status.enumerated) {
        session->status.state = SLASHVIBE_TX_USB_STATE_WAIT_DEVICE;
    }
}

bool slashvibe_tx_usb_session_on_enumerated(
    slashvibe_tx_usb_session_t *session)
{
    if (session == NULL || !session->status.power_ready ||
        session->status.state == SLASHVIBE_TX_USB_STATE_POWER_FAULT ||
        session->status.state == SLASHVIBE_TX_USB_STATE_STOPPED ||
        session->status.state == SLASHVIBE_TX_USB_STATE_DISABLED) return false;
    session->status.enumerated = true;
    session->status.protocol_ready = false;
    session->status.ping_pending = false;
    session->status.enumerations++;
    session->handshake_replies = 0u;
    session->rx_wire_sequence_valid = false;
    reset_parser(session);
    session->status.state = SLASHVIBE_TX_USB_STATE_HANDSHAKE;
    return true;
}

void slashvibe_tx_usb_session_on_disconnected(
    slashvibe_tx_usb_session_t *session)
{
    if (session == NULL) return;
    if (session->status.enumerated) session->status.disconnects++;
    session->status.enumerated = false;
    session->status.protocol_ready = false;
    session->status.ping_pending = false;
    session->handshake_replies = 0u;
    reset_parser(session);
    if (session->status.state != SLASHVIBE_TX_USB_STATE_DISABLED &&
        session->status.state != SLASHVIBE_TX_USB_STATE_STOPPED &&
        session->status.state != SLASHVIBE_TX_USB_STATE_POWER_FAULT) {
        session->status.state = session->status.power_ready ?
            SLASHVIBE_TX_USB_STATE_WAIT_DEVICE : SLASHVIBE_TX_USB_STATE_WAIT_POWER;
    }
}

void slashvibe_tx_usb_session_stop(slashvibe_tx_usb_session_t *session)
{
    if (session == NULL || session->status.state == SLASHVIBE_TX_USB_STATE_DISABLED)
        return;
    slashvibe_tx_usb_session_on_disconnected(session);
    session->status.state = SLASHVIBE_TX_USB_STATE_STOPPED;
}

bool slashvibe_tx_usb_session_request_ping(
    slashvibe_tx_usb_session_t *session,
    uint64_t now_us,
    uint8_t wire[SLASHVIBE_AW_UART_MAX_WIRE],
    size_t *wire_length)
{
    if (session == NULL || wire == NULL || wire_length == NULL ||
        !session->status.enumerated || session->status.ping_pending) return false;
    session->status.pings_requested++;
    session->tx_wire_sequence = next_nonzero_u16(session->tx_wire_sequence);
    session->next_inner_sequence = next_nonzero_u8(session->next_inner_sequence);
    /* After a PING timeout, reserve its token until a separate heartbeat rejects late PONGs. */
    if (session->control.guard_token && session->next_inner_sequence == session->control.token) {
        session->next_inner_sequence = next_nonzero_u8(session->next_inner_sequence);
    }
    const uint8_t payload[SLASHVIBE_AW_UART_PAYLOAD_SIZE] = {
        SLASHVIBE_TX_USB_PING_REQUEST,
        session->next_inner_sequence,
        SLASHVIBE_TX_USB_PING_MAGIC_0,
        SLASHVIBE_TX_USB_PING_MAGIC_1,
    };
    if (!slashvibe_aw_uart_frame_encode(SLASHVIBE_AW_UART_CHANNEL_CONTROL,
                                        session->tx_wire_sequence, payload,
                                        sizeof(payload), wire,
                                        SLASHVIBE_AW_UART_MAX_WIRE,
                                        wire_length)) {
        session->status.tx_errors++;
        return false;
    }
    session->pending_inner_sequence = session->next_inner_sequence;
    session->pending_since_us = now_us;
    session->last_activity_us = now_us;
    session->status.ping_pending = true;
    session->status.pings_sent++;
    return true;
}

bool slashvibe_tx_usb_session_encode_ota(
    slashvibe_tx_usb_session_t *session,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t decoded[SLASHVIBE_AW_UART_TX_MAX_DECODED],
    uint8_t wire[SLASHVIBE_AW_UART_TX_MAX_WIRE],
    size_t *wire_length,
    uint16_t *wire_sequence)
{
    if (session == NULL || session->status.shipping.maintenance_blocked ||
        payload == NULL || payload_length == 0u ||
        decoded == NULL || wire == NULL || wire_length == NULL ||
        wire_sequence == NULL || !session->status.enumerated ||
        !session->status.protocol_ready) {
        return false;
    }
    session->tx_wire_sequence = next_nonzero_u16(session->tx_wire_sequence);
    if (!slashvibe_aw_uart_frame_encode_ex(
            SLASHVIBE_AW_UART_CHANNEL_OTA, session->tx_wire_sequence,
            payload, payload_length, decoded,
            SLASHVIBE_AW_UART_TX_MAX_DECODED, wire,
            SLASHVIBE_AW_UART_TX_MAX_WIRE, wire_length)) {
        session->status.tx_errors++;
        return false;
    }
    *wire_sequence = session->tx_wire_sequence;
    session->ota_expected_sequence = *wire_sequence;
    return true;
}

void slashvibe_tx_usb_session_note_tx_error(
    slashvibe_tx_usb_session_t *session)
{
    if (session == NULL) return;
    session->status.tx_errors++;
    session->status.ping_pending = false;
}

void slashvibe_tx_usb_session_feed(slashvibe_tx_usb_session_t *session,
                                   const uint8_t *bytes,
                                   size_t length,
                                   uint64_t now_us)
{
    if (session == NULL || (bytes == NULL && length != 0u) ||
        !session->status.enumerated) return;
    const uint32_t frames_before = session->parser.frame_errors;
    const uint32_t crc_before = session->parser.crc_errors;
    feed_context_t context = {.session = session, .now_us = now_us};
    session->status.rx_bytes += (uint32_t)length;
    slashvibe_aw_uart_parser_feed(&session->parser, bytes, length,
                                  handle_tx_usb_frame, &context);
    session->status.frame_errors += session->parser.frame_errors - frames_before;
    session->status.crc_errors += session->parser.crc_errors - crc_before;
}

bool slashvibe_tx_usb_session_tick(
    slashvibe_tx_usb_session_t *session,
    uint64_t now_us,
    uint32_t timeout_ms,
    uint32_t heartbeat_ms,
    uint8_t wire[SLASHVIBE_AW_UART_MAX_WIRE],
    size_t *wire_length)
{
    if (session == NULL || !session->status.enumerated) return false;
    if (session->status.ping_pending &&
        now_us - session->pending_since_us >= (uint64_t)timeout_ms * 1000u) {
        session->status.ping_pending = false;
        session->status.ping_timeouts++;
        session->control.sequence = 0u;
        invalidate_shipping(session);
        session->handshake_replies = 0u;
        session->status.protocol_ready = false;
        session->status.state = SLASHVIBE_TX_USB_STATE_HANDSHAKE;
        session->last_activity_us = now_us;
    }
    if (!session->status.ping_pending &&
        (session->last_activity_us == 0u ||
         now_us - session->last_activity_us >= (uint64_t)heartbeat_ms * 1000u)) {
        return slashvibe_tx_usb_session_request_ping(session, now_us, wire,
                                                     wire_length);
    }
    return false;
}

void slashvibe_tx_usb_session_get_status(
    const slashvibe_tx_usb_session_t *session,
    slashvibe_tx_usb_session_status_t *status)
{
    if (session == NULL || status == NULL) return;
    *status = session->status;
}
