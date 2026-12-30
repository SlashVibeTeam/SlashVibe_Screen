#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_aw_uart_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_TX_USB_PING_REQUEST 0x1eu
#define SLASHVIBE_TX_USB_PING_REPLY   0x1fu
#define SLASHVIBE_TX_USB_PING_MAGIC_0 0xa5u
#define SLASHVIBE_TX_USB_PING_MAGIC_1 0x5au
#define SLASHVIBE_TX_USB_HANDSHAKE_REPLIES 2u

typedef struct {
    uint16_t sequence; /* Zero requests a P4-assigned wire sequence before transmission. */
    uint16_t payload_length;
    uint8_t payload[SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD];
} slashvibe_tx_usb_control_frame_t;

/* Check only reserved channel 1 formats. TX firmware interprets other opcodes. */
static inline bool slashvibe_tx_usb_control_valid(const slashvibe_tx_usb_control_frame_t *request)
{
    if (!request || !request->payload_length || request->payload_length > sizeof(request->payload)) {
        return false;
    }
    const uint8_t *payload = request->payload;
    return payload[0] != SLASHVIBE_TX_USB_PING_REPLY &&
           (payload[0] != SLASHVIBE_TX_USB_PING_REQUEST ||
            (request->payload_length == SLASHVIBE_AW_UART_PAYLOAD_SIZE &&
             payload[2] == SLASHVIBE_TX_USB_PING_MAGIC_0 &&
             payload[3] == SLASHVIBE_TX_USB_PING_MAGIC_1));
}

typedef enum {
    SLASHVIBE_TX_USB_SHIP_QUERY = 0,
    SLASHVIBE_TX_USB_SHIP_ARM = 1,
    SLASHVIBE_TX_USB_SHIP_CANCEL = 2,
} slashvibe_tx_usb_ship_operation_t;

typedef enum {
    SLASHVIBE_TX_USB_SHIP_IDLE = 0,
    SLASHVIBE_TX_USB_SHIP_QUEUED,
    SLASHVIBE_TX_USB_SHIP_WAITING,
    SLASHVIBE_TX_USB_SHIP_CONFIRMED,
    SLASHVIBE_TX_USB_SHIP_TIMEOUT,
    SLASHVIBE_TX_USB_SHIP_DISCONNECTED,
    SLASHVIBE_TX_USB_SHIP_SEND_FAILED,
} slashvibe_tx_usb_ship_outcome_t;

typedef struct {
    slashvibe_tx_usb_ship_outcome_t outcome;
    uint8_t operation, state, result;
    uint16_t sequence;
    uint32_t generation;
    bool pending, valid, maintenance_blocked;
} slashvibe_tx_usb_ship_status_t;

#define SLASHVIBE_TX_USB_OTA_PRODUCT_ID_SIZE 8u
#define SLASHVIBE_TX_USB_OTA_PRODUCT_ID "AW366TX"
#define SLASHVIBE_TX_USB_OTA_AC710_PRODUCT_ID "AC710TX"
#define SLASHVIBE_TX_USB_OTA_CHUNK_MAX 192u
#define SLASHVIBE_TX_USB_OTA_IMAGE_MAX (232u * 1024u)
#define SLASHVIBE_TX_USB_OTA_AC710_IMAGE_MAX (1004u * 1024u)
#define SLASHVIBE_TX_USB_OTA_BEGIN_PAYLOAD_SIZE 19u
#define SLASHVIBE_TX_USB_OTA_DATA_PREFIX_SIZE 5u
#define SLASHVIBE_TX_USB_OTA_STATUS_PAYLOAD_SIZE 13u

typedef enum {
    SLASHVIBE_TX_USB_OTA_OP_BEGIN = 0x01,
    SLASHVIBE_TX_USB_OTA_OP_DATA = 0x02,
    SLASHVIBE_TX_USB_OTA_OP_END = 0x03,
    SLASHVIBE_TX_USB_OTA_OP_ABORT = 0x04,
    SLASHVIBE_TX_USB_OTA_OP_QUERY = 0x05,
    SLASHVIBE_TX_USB_OTA_OP_STATUS = 0x80,
} slashvibe_tx_usb_ota_opcode_t;

typedef enum {
    SLASHVIBE_TX_USB_OTA_STATE_RUNNING = 0x00,
    SLASHVIBE_TX_USB_OTA_STATE_ENTERING = 0x01,
    SLASHVIBE_TX_USB_OTA_STATE_READY = 0x02,
    SLASHVIBE_TX_USB_OTA_STATE_RECEIVING = 0x03,
    SLASHVIBE_TX_USB_OTA_STATE_VERIFYING = 0x04,
    SLASHVIBE_TX_USB_OTA_STATE_BURNING = 0x05,
    SLASHVIBE_TX_USB_OTA_STATE_REBOOT_PENDING = 0x06,
    SLASHVIBE_TX_USB_OTA_STATE_ABORTING = 0x07,
    SLASHVIBE_TX_USB_OTA_STATE_BUSY = 0x80,
    SLASHVIBE_TX_USB_OTA_STATE_POWER_LOW = 0x81,
    SLASHVIBE_TX_USB_OTA_STATE_INVALID_IMAGE = 0x82,
    SLASHVIBE_TX_USB_OTA_STATE_IMAGE_TOO_LARGE = 0x83,
    SLASHVIBE_TX_USB_OTA_STATE_PROTOCOL_ERROR = 0x84,
    SLASHVIBE_TX_USB_OTA_STATE_WRITE_ERROR = 0x85,
    SLASHVIBE_TX_USB_OTA_STATE_VERIFY_ERROR = 0x86,
    SLASHVIBE_TX_USB_OTA_STATE_BOOT_INFO_ERROR = 0x87,
} slashvibe_tx_usb_ota_state_t;

typedef struct {
    bool valid;
    uint16_t sequence;
    uint8_t state;
    uint8_t detail;
    uint32_t next_offset;
    uint16_t max_chunk;
    uint32_t current_revision;
    uint32_t generation;
} slashvibe_tx_usb_ota_status_t;

typedef enum {
    SLASHVIBE_TX_USB_STATE_DISABLED = 0,
    SLASHVIBE_TX_USB_STATE_WAIT_POWER,
    SLASHVIBE_TX_USB_STATE_WAIT_DEVICE,
    SLASHVIBE_TX_USB_STATE_HANDSHAKE,
    SLASHVIBE_TX_USB_STATE_READY,
    SLASHVIBE_TX_USB_STATE_POWER_FAULT,
    SLASHVIBE_TX_USB_STATE_STOPPED,
} slashvibe_tx_usb_state_t;

typedef struct {
    slashvibe_tx_usb_state_t state;
    bool power_ready;
    bool enumerated;
    bool protocol_ready;
    bool ping_pending;
    uint32_t power_not_ready;
    uint32_t power_faults;
    uint32_t enumerations;
    uint32_t disconnects;
    uint32_t rx_bytes;
    uint32_t valid_frames;
    uint32_t frame_errors;
    uint32_t crc_errors;
    uint32_t protocol_errors;
    uint32_t sequence_gaps;
    uint32_t pings_requested;
    uint32_t pings_sent;
    uint32_t ping_replies;
    uint32_t ping_timeouts;
    uint32_t tx_errors;
    uint32_t ota_status_frames;
    uint32_t pair_frames;
    uint32_t pair_queue_drops;
    uint32_t log_queue_drops;
    uint32_t rtt_last_us;
    uint32_t rtt_min_us;
    uint32_t rtt_max_us;
    uint64_t rtt_sum_us;
    slashvibe_tx_usb_ship_status_t shipping;
    slashvibe_tx_usb_ota_status_t ota;
} slashvibe_tx_usb_session_status_t;

typedef struct {
    slashvibe_aw_uart_parser_t parser;
    slashvibe_tx_usb_session_status_t status;
    uint16_t tx_wire_sequence;
    uint16_t ota_expected_sequence;
    uint16_t rx_wire_sequence;
    bool rx_wire_sequence_valid;
    uint8_t next_inner_sequence;
    uint8_t pending_inner_sequence;
    uint8_t handshake_replies;
    uint64_t pending_since_us;
    uint64_t last_activity_us;
    bool ac710_compat;
    uint8_t pair_rx[8][8];
    uint8_t pair_rx_head;
    uint8_t pair_rx_count;
    uint8_t log_rx[8][13];
    uint16_t log_request_sequence;
    uint8_t log_replies_left;
    uint64_t log_deadline_us;
    uint8_t log_rx_head;
    uint8_t log_rx_count;
    uint64_t shipping_deadline_us;
    struct {
        uint16_t sequence;
        uint16_t last_extension_sequence;
        slashvibe_tx_usb_control_frame_t reply;
        uint8_t token;
        bool ping;
        bool guard_token;
    } control;
} slashvibe_tx_usb_session_t;

/* Only the TX USB worker encodes channel 1 under the session lock. This never blocks.
 * Success reserves a reply slot. Clear control.sequence on receipt, timeout or cancellation. */
bool slashvibe_tx_usb_session_encode_control(slashvibe_tx_usb_session_t *session,
    const slashvibe_tx_usb_control_frame_t *request, uint8_t *wire, size_t capacity,
    size_t *length);

/* One bounded request; no automatic replay after a timeout/disconnect.
 * Only an OK/NORMAL QUERY or CANCEL releases the maintenance guard. */
bool slashvibe_tx_usb_session_request_shipping(slashvibe_tx_usb_session_t *session,
    uint8_t operation, uint64_t now_us);
bool slashvibe_tx_usb_session_encode_shipping(slashvibe_tx_usb_session_t *session,
    uint64_t now_us, uint8_t *wire, size_t capacity, size_t *length);
void slashvibe_tx_usb_session_shipping_tick(slashvibe_tx_usb_session_t *session,
    uint64_t now_us);
void slashvibe_tx_usb_session_shipping_send_failed(slashvibe_tx_usb_session_t *session);

void slashvibe_tx_usb_session_init(slashvibe_tx_usb_session_t *session,
                                   bool enabled);
/* Select only during setup, before enumeration; default stays upstream 1/2. */
void slashvibe_tx_usb_session_set_ac710(slashvibe_tx_usb_session_t *session,
                                      bool enabled);
bool slashvibe_tx_usb_session_take_log(slashvibe_tx_usb_session_t *session,
                                     uint8_t payload[13]);
bool slashvibe_tx_usb_session_request_log(slashvibe_tx_usb_session_t *session, uint64_t now_us,
    uint8_t *wire, size_t capacity, size_t *wire_length);
bool slashvibe_tx_usb_session_take_pair(slashvibe_tx_usb_session_t *session,
                                      uint8_t payload[8]);
bool slashvibe_tx_usb_session_encode_pair(slashvibe_tx_usb_session_t *session,
    const uint8_t payload[8], uint8_t wire[SLASHVIBE_AW_UART_PAIR_MAX_WIRE],
    size_t *wire_length);
void slashvibe_tx_usb_session_set_power(slashvibe_tx_usb_session_t *session,
                                        bool ready,
                                        bool fault);
bool slashvibe_tx_usb_session_on_enumerated(
    slashvibe_tx_usb_session_t *session);
void slashvibe_tx_usb_session_on_disconnected(
    slashvibe_tx_usb_session_t *session);
void slashvibe_tx_usb_session_stop(slashvibe_tx_usb_session_t *session);
bool slashvibe_tx_usb_session_request_ping(
    slashvibe_tx_usb_session_t *session,
    uint64_t now_us,
    uint8_t wire[SLASHVIBE_AW_UART_MAX_WIRE],
    size_t *wire_length);
bool slashvibe_tx_usb_session_encode_ota(
    slashvibe_tx_usb_session_t *session,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t decoded[SLASHVIBE_AW_UART_TX_MAX_DECODED],
    uint8_t wire[SLASHVIBE_AW_UART_TX_MAX_WIRE],
    size_t *wire_length,
    uint16_t *wire_sequence);
void slashvibe_tx_usb_session_note_tx_error(
    slashvibe_tx_usb_session_t *session);
void slashvibe_tx_usb_session_feed(slashvibe_tx_usb_session_t *session,
                                   const uint8_t *bytes,
                                   size_t length,
                                   uint64_t now_us);
bool slashvibe_tx_usb_session_tick(
    slashvibe_tx_usb_session_t *session,
    uint64_t now_us,
    uint32_t timeout_ms,
    uint32_t heartbeat_ms,
    uint8_t wire[SLASHVIBE_AW_UART_MAX_WIRE],
    size_t *wire_length);
void slashvibe_tx_usb_session_get_status(
    const slashvibe_tx_usb_session_t *session,
    slashvibe_tx_usb_session_status_t *status);

#ifdef __cplusplus
}
#endif
