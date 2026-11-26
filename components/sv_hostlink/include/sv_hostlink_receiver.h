#pragma once

#include "slashvibe_hostlink_types.h"
#include "slashvibe_hostlink_snapshot.h"
#include "sv_hostlink_fragments.h"
#include "sv_hostlink_app_config.h"
#include "slashvibe_hostlink_device_info.h"

typedef void (*slashvibe_hostlink_cards_reader_t)(
    slashvibe_hostlink_status_t status,
    const slashvibe_cards_state_t *cards,
    void *user_ctx);

typedef enum {
    SLASHVIBE_HOSTLINK_FOCUS_SHIFT_UNAVAILABLE = 0,
    SLASHVIBE_HOSTLINK_FOCUS_SHIFT_SHIFTED,
    SLASHVIBE_HOSTLINK_FOCUS_SHIFT_GLOBAL_BOUNDARY,
} slashvibe_hostlink_focus_shift_result_t;

typedef struct {
    uint8_t authority;
    uint32_t epoch;
    uint32_t revision;
    uint32_t digest;
    bool duplicate;
    uint8_t nack_code;
    uint32_t nack_detail;
} sv_hostlink_task_ack_t;

typedef struct {
    uint64_t sequence;
    slashvibe_hostlink_snapshot_parse_result_t parse;
    sv_hostlink_task_ack_t ack;
    bool committed;
} sv_hostlink_receive_result_t;

/* publish sees one complete message. Its bytes are borrowed for this call.
 * Success makes the new version visible before HostLink acknowledges the sequence. */
typedef slashvibe_hostlink_snapshot_result_t (*sv_hostlink_publish_fn)(
    const sv_hostlink_message_t *message, uint32_t now_ms, uint32_t timeout_ms,
    sv_hostlink_receive_result_t *out);

typedef struct {
    void (*reset)(void);
    slashvibe_hostlink_snapshot_result_t (*feed_hdlc)(
        const uint8_t *frame, uint16_t length, uint32_t now_ms, uint32_t timeout_ms,
        sv_hostlink_publish_fn publish, sv_hostlink_receive_result_t *out);
} sv_hostlink_snapshot_channel_t;

/* Referenced only when a snapshot consumer is linked. */
extern const sv_hostlink_snapshot_channel_t sv_hostlink_snapshot_channel;

/* All mutation callbacks are serialized with the HostLink session transaction.
 * Capture callbacks obey their time budget. No consumer may re-enter the session. */
typedef struct {
    bool (*buffers_ready)(void);
    bool (*pool_ready)(void);
    bool (*stale)(void);
    void (*begin_connection)(void);
    void (*mark_stale)(void);
    bool (*mark_unavailable)(uint32_t timeout_ms);
    bool (*ready)(uint32_t timeout_ms, bool *out);
    bool (*capture)(slashvibe_cards_state_t *cards, uint32_t timeout_ms,
                    slashvibe_hostlink_status_t *status);
    bool (*capture_summary)(sv_hostlink_task_summary_t *summary, uint32_t timeout_ms,
                            slashvibe_hostlink_status_t *status);
    bool (*try_read)(slashvibe_hostlink_cards_reader_t reader, void *ctx);
    slashvibe_hostlink_focus_shift_result_t (*focus)(
        uint64_t task_id, int8_t direction, bool absolute, const sv_task_read_state_t *reading,
        uint64_t *target, slashvibe_hostlink_cards_reader_t reader, void *ctx, uint32_t timeout_ms);
} sv_hostlink_task_store_ops_t;

struct sv_hostlink_receiver {
    const sv_hostlink_snapshot_channel_t *channel;
    sv_hostlink_publish_fn publish;
    sv_hostlink_task_limits_t limits;
    /* Optional. A statically initialized consumer can omit both lifecycle hooks. */
    void (*init)(void);
    bool (*reset)(void);
    /* Default task store's bounded reads, health and navigation operations. */
    const sv_hostlink_task_store_ops_t *store;
};
