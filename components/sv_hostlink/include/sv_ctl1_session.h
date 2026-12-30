#pragma once

#include "sv_ctl1_json.h"

enum { SV_CTL1_REPLY_SLOTS = 2, SV_CTL1_CACHE_SLOTS = 8 };

typedef struct sv_ctl1_device sv_ctl1_device_t;
typedef const char *(*sv_ctl1_method_fn)(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
typedef struct {
    const char *target;
    const char *name;
    sv_ctl1_method_fn handle; /* NULL for outbound event names advertised in discovery. */
    uint32_t timeout_ms; /* Zero for immediate, nonblocking queries. */
} sv_ctl1_method_t;

typedef struct {
    uint32_t generation;
    uint32_t id;
    uint32_t started_ms;
    uint32_t timeout_ms;
} sv_ctl1_ticket_t;

/* Before queueing, start may validate and update timeout_ms. Copy the ticket and arguments.
 * take copies the final result. abandon reports whether the action may have taken effect. */
typedef struct {
    const char *(*start)(const sv_ctl1_device_t *, const sv_ctl1_method_t *,
                         sv_ctl1_ticket_t *, sv_ctl1_value_t);
    bool (*take)(sv_ctl1_ticket_t, char *body, size_t size, const char **code, uint32_t *finished_ms);
    bool (*abandon)(sv_ctl1_ticket_t);
} sv_ctl1_worker_t;

struct sv_ctl1_device {
    const sv_ctl1_worker_t *worker;
    const char *mode;
    const sv_ctl1_method_t *methods; /* Sorted by (target,name) in discovery order. */
    size_t method_count;
    const char *board;
    const char *firmware;
    const char *application;
    bool (*read_recovery_evidence)(bool *recovered, const char **last_invalid);
    const char *idf;
    const uint8_t *elf_sha256; /* 32 bytes from the running app descriptor */
};

const char *sv_ctl1_hello(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_list(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_firmware(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_ota_inspect(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
bool sv_ctl1_ascii_string(const char *s, char out[131]);

typedef struct {
    uint32_t id;
    char request[SV_CTL1_JSON_MAX + 1];
    char reply[SV_CTL1_JSON_MAX + 1];
} sv_ctl1_terminal_t;

/* Single CDC reader owns the session. Store outside the task stack. */
typedef struct {
    bool ready;
    bool rejected;
    uint8_t next_slot;
    uint32_t high_id;
    uint32_t generation;
    const sv_ctl1_worker_t *worker;
    sv_ctl1_method_fn worker_handle; /* CDC reader only, valid while worker != NULL. */
    sv_ctl1_ticket_t ticket;
    char inflight_request[SV_CTL1_JSON_MAX + 1];
    uint32_t reject_ms;
    uint32_t rejected_suppressed;
    sv_ctl1_terminal_t cache[SV_CTL1_CACHE_SLOTS];
    char normalized[SV_CTL1_JSON_MAX + 1];
    char transient[SV_CTL1_JSON_MAX + 1];
} sv_ctl1_session_t;

void sv_ctl1_session_reset(sv_ctl1_session_t *session, uint32_t generation);
const char *sv_ctl1_poll_action(sv_ctl1_session_t *session, uint32_t now_ms);
/* Return a conflict error body with the authoritative revision. */
const char *sv_ctl1_conflict(char *body, size_t size, uint32_t revision);
/* Complete wire reply, valid until the next call. NULL means still in flight or rate limited.
 * waiting_replies counts previously completed replies still queued for TX. */
const char *sv_ctl1_request(sv_ctl1_session_t *session, const char *body,
                            const sv_ctl1_device_t *device, uint32_t now_ms,
                            unsigned waiting_replies);
const char *sv_ctl1_reject(sv_ctl1_session_t *session, const char *code, uint32_t now_ms);
