#pragma once

#include "sv_ctl1_session.h"

typedef enum {
    SV_CTL1_TX_SENT,
    SV_CTL1_TX_BUSY,    /* No bytes written, safe to retry before the deadline. */
    SV_CTL1_TX_FAILED,
    SV_CTL1_TX_PARTIAL, /* Invalidate binding; only a disconnect can re-enable it. */
} sv_ctl1_tx_result_t;

typedef struct {
    uint32_t (*generation)(void);
    uint32_t (*now_ms)(void);
    sv_ctl1_tx_result_t (*try_frame)(const char *wire, size_t length, uint32_t generation);
} sv_ctl1_transport_t;

typedef struct {
    uint32_t ready_ms;
    size_t length;
    char wire[SV_CTL1_JSON_MAX];
} sv_ctl1_reply_t;

/* One zero-initialized instance per CDC reader, never allocated on a task stack. */
typedef struct {
    sv_ctl1_session_t session;
    char request_json[SV_CTL1_JSON_MAX + 1];
    sv_ctl1_reply_t pending[SV_CTL1_REPLY_SLOTS];
    unsigned head, count;
    uint32_t generation, tx_failures, event_sequence;
    bool quarantined;
    sv_ctl1_device_t device;
    const sv_ctl1_transport_t *transport;
} sv_ctl1_stream_t;

void sv_ctl1_stream_reset(sv_ctl1_stream_t *s, const sv_ctl1_device_t *device,
                          const sv_ctl1_transport_t *transport);
void sv_ctl1_stream_receive(sv_ctl1_stream_t *s, const uint8_t *data, size_t size, uint32_t now_ms);
bool sv_ctl1_stream_poll(sv_ctl1_stream_t *s);

/* Best-effort on this binding only. Never queues or displaces a reply. */
bool sv_ctl1_stream_try_event(sv_ctl1_stream_t *s, const char *target, const char *method, const char *body);

/* CDC reader only. A non-NULL allowed_wait authorizes a single worker method,
 * never an already queued reply. The event is sent synchronously or dropped. */
sv_ctl1_tx_result_t sv_ctl1_stream_emit_event(sv_ctl1_stream_t *s, const char *target,
                                             const char *method, const char *body,
                                             sv_ctl1_method_fn allowed_wait);
