#include "sv_ctl1_session.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>


static bool equals(sv_ctl1_value_t v, const char *text)
{
    size_t size = strlen(text);
    return v.size == size && memcmp(v.text, text, size) == 0;
}

static bool method_valid(sv_ctl1_value_t v)
{
    if(v.size < 7 || v.size > 66 || *v.text != '"') return false;
    bool first = true;
    unsigned dots = 0;
    for(size_t i = 1; i < v.size - 1; ++i) {
        char ch = v.text[i];
        if(ch >= 'a' && ch <= 'z') first = false;
        else if(!first && ch == '.') { ++dots; first = true; }
        else if(first || (ch != '_' && (ch < '0' || ch > '9'))) return false;
    }
    return !first && dots == 2;
}

static bool retryable(const char *code)
{
    return strcmp(code, "busy") == 0 || strcmp(code, "unavailable") == 0 || strcmp(code, "timeout") == 0;
}

static void error(char *dst, uint32_t id, sv_ctl1_value_t target, sv_ctl1_value_t method,
                  const char *code)
{
    snprintf(dst, SV_CTL1_JSON_MAX + 1,
             "{\"id\":%" PRIu32 ",\"target\":%.*s,\"method\":%.*s,"
             "\"error\":{\"code\":\"%s\",\"retryable\":%s}}",
             id, (int)target.size, target.text, (int)method.size, method.text,
             code, retryable(code) ? "true" : "false");
}

void sv_ctl1_session_reset(sv_ctl1_session_t *s, uint32_t generation)
{
    if(s->worker) (void)s->worker->abandon(s->ticket);
    memset(s, 0, sizeof(*s));
    s->generation = generation;
}

const char *sv_ctl1_reject(sv_ctl1_session_t *s, const char *code, uint32_t now)
{
    if(s->rejected && now - s->reject_ms < 1000) {
        ++s->rejected_suppressed;
        return NULL;
    }
    s->rejected = true;
    s->reject_ms = now;
    error(s->transient, 0, (sv_ctl1_value_t){"\"ESP32P4\"", 9},
          (sv_ctl1_value_t){"\"sys.frame.reject\"", 18}, code);
    return s->transient;
}

const char *sv_ctl1_conflict(char *body, size_t size, uint32_t revision)
{
    int n = snprintf(body, size, "{\"code\":\"conflict\",\"retryable\":false,\"revision\":%" PRIu32 "}", revision);
    return n >= 0 && (size_t)n < size ? "conflict" : "too_large";
}

/* Register a terminal before handing the wire reply to the bounded writer. */
static const char *finish(sv_ctl1_session_t *s, uint32_t id, const char *request, const char *code)
{
    sv_ctl1_terminal_t *slot = &s->cache[s->next_slot];
    s->next_slot = (s->next_slot + 1) % SV_CTL1_CACHE_SLOTS;
    slot->id = id;
    strcpy(slot->request, request);
    sv_ctl1_value_t root = {slot->request, strlen(slot->request)};
    sv_ctl1_value_t target = sv_ctl1_json_member(root, "target");
    sv_ctl1_value_t method = sv_ctl1_json_member(root, "method");
    if(!code || strcmp(code, "conflict") == 0) {
        int n = snprintf(slot->reply, sizeof(slot->reply),
                         "{\"id\":%" PRIu32 ",\"target\":%.*s,\"method\":%.*s,\"%s\":%s}",
                         id, (int)target.size, target.text, (int)method.size, method.text,
                         code ? "error" : "ok", s->transient);
        if(n >= 0 && (size_t)n < sizeof(slot->reply)) return slot->reply;
        code = "too_large";
    }
    error(slot->reply, id, target, method, code);
    return slot->reply;
}

const char *sv_ctl1_poll_action(sv_ctl1_session_t *s, uint32_t now)
{
    if(!s->worker) return NULL;
    const char *code = NULL;
    uint32_t finished = 0;
    if(s->worker->take(s->ticket, s->transient, sizeof(s->transient), &code, &finished)) {
        if(finished - s->ticket.started_ms >= s->ticket.timeout_ms && (!code || strcmp(code, "timeout") != 0))
            code = "outcome_unknown";
    } else {
        if(now - s->ticket.started_ms < s->ticket.timeout_ms) return NULL;
        code = s->worker->abandon(s->ticket) ? "outcome_unknown" : "timeout";
    }
    s->worker = NULL;
    s->worker_handle = NULL;
    return finish(s, s->ticket.id, s->inflight_request, code);
}

/* These fields borrow the current normalized buffer. Copy arguments before
 * queuing and compare the entire request on replay. */
typedef struct {
    uint32_t id;
    sv_ctl1_value_t target, method, args;
} request_t;

static const char *request_error(sv_ctl1_session_t *s, const request_t *request, const char *code)
{
    error(s->transient, request->id, request->target, request->method, code);
    return s->transient;
}

static const char *parse_request(sv_ctl1_value_t root, request_t *request)
{
    request->target = sv_ctl1_json_member(root, "target");
    request->method = sv_ctl1_json_member(root, "method");
    request->args = sv_ctl1_json_member(root, "args");
    if (!equals(request->target, "\"ESP32P4\"") && !equals(request->target, "\"RX\"") &&
        !equals(request->target, "\"TX\"")) {
        return request->target.size ? "unsupported_target" : "bad_request";
    }
    if (!sv_ctl1_json_uint(sv_ctl1_json_member(root, "id"), &request->id) ||
        !request->id || !method_valid(request->method)) {
        return "bad_request";
    }
    return NULL;
}

static const sv_ctl1_method_t *find_method(const sv_ctl1_device_t *device,
                                           const request_t *request, bool *known_method)
{
    *known_method = false;
    for (size_t i = 0; i < device->method_count; ++i) {
        const sv_ctl1_method_t *entry = &device->methods[i];
        if (!entry->handle || request->method.size != strlen(entry->name) + 2 ||
            memcmp(request->method.text + 1, entry->name, request->method.size - 2) != 0) {
            continue;
        }
        *known_method = true;
        if (request->target.size == strlen(entry->target) + 2 &&
            memcmp(request->target.text + 1, entry->target, request->target.size - 2) == 0) {
            return entry;
        }
    }
    return NULL;
}

/* An old ID can wait for its original result or replay it, but cannot start another job. */
static const char *replay_request(sv_ctl1_session_t *s, const request_t *request)
{
    if (s->worker && s->ticket.id == request->id) {
        return strcmp(s->inflight_request, s->normalized) == 0
                   ? NULL : request_error(s, request, "id_reused");
    }
    for (unsigned i = 0; i < SV_CTL1_CACHE_SLOTS; ++i) {
        const sv_ctl1_terminal_t *slot = &s->cache[i];
        if (slot->id == request->id) {
            return strcmp(slot->request, s->normalized) == 0
                       ? slot->reply : request_error(s, request, "id_reused");
        }
    }
    return request_error(s, request, "expired_id");
}

static const char *start_action(sv_ctl1_session_t *s, const sv_ctl1_device_t *device,
                                const sv_ctl1_method_t *entry, const request_t *request, uint32_t now)
{
    if (s->worker) {
        return "busy";
    }
    if (!device->worker) {
        return "unavailable";
    }
    s->ticket = (sv_ctl1_ticket_t){
        .generation = s->generation, .id = request->id,
        .started_ms = now, .timeout_ms = entry->timeout_ms,
    };
    strcpy(s->inflight_request, s->normalized);
    s->worker = device->worker;
    s->worker_handle = entry->handle;
    const char *code = s->worker->start(device, entry, &s->ticket, request->args);
    if (code) {
        s->worker = NULL;
        s->worker_handle = NULL;
    }
    return code;
}

static const char *dispatch_request(sv_ctl1_session_t *s, const sv_ctl1_device_t *device,
                                    const request_t *request, uint32_t now, unsigned waiting_replies)
{
    bool known_method;
    const sv_ctl1_method_t *entry = find_method(device, request, &known_method);
    bool hello = entry && entry->handle == sv_ctl1_hello;
    if (!s->ready && !(hello && request->id == 1)) {
        return request_error(s, request, "unavailable");
    }
    if (request->id <= s->high_id) {
        return replay_request(s, request);
    }
    s->high_id = request->id;

    /* A queued synchronous reply uses one slot. An action can still reserve the other. */
    const char *code;
    bool action = entry && entry->timeout_ms;
    if (waiting_replies >= (action ? SV_CTL1_REPLY_SLOTS : 1)) {
        code = "busy";
    } else if (!entry) {
        code = known_method ? "unsupported_target" : "unsupported_method";
    } else if (hello && request->id != 1) {
        code = "invalid_argument";
    } else if (action) {
        code = start_action(s, device, entry, request, now);
        if (!code) {
            return NULL;
        }
    } else {
        code = entry->handle(device, request->args, s->transient, sizeof(s->transient));
        if (hello && !code) {
            s->ready = true;
        }
    }
    return finish(s, request->id, s->normalized, code);
}

const char *sv_ctl1_request(sv_ctl1_session_t *s, const char *body, const sv_ctl1_device_t *device,
                            uint32_t now, unsigned waiting_replies)
{
    if (!sv_ctl1_json_normalize(body, s->normalized)) {
        return sv_ctl1_reject(s, "bad_frame", now);
    }
    sv_ctl1_value_t root = {s->normalized, strlen(s->normalized)};
    request_t request;
    const char *code = parse_request(root, &request);
    if (code) {
        return sv_ctl1_reject(s, code, now);
    }
    if (sv_ctl1_json_count(root) != 4 || !request.args.size || *request.args.text != '{') {
        return request_error(s, &request, "bad_request");
    }
    return dispatch_request(s, device, &request, now, waiting_replies);
}
