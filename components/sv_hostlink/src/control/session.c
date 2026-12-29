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
    s->next_slot = (s->next_slot + 1) % 8;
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
        if(finished - s->ticket.started_ms >= s->timeout_ms && (!code || strcmp(code, "timeout") != 0))
            code = "outcome_unknown";
    } else {
        if(now - s->ticket.started_ms < s->timeout_ms) return NULL;
        code = s->worker->abandon(s->ticket) ? "outcome_unknown" : "timeout";
    }
    s->worker = NULL;
    s->worker_handle = NULL;
    return finish(s, s->ticket.id, s->inflight_request, code);
}

const char *sv_ctl1_request(sv_ctl1_session_t *s, const char *body, const sv_ctl1_device_t *device,
                            uint32_t now, unsigned waiting_replies)
{
    if(!sv_ctl1_json_normalize(body, s->normalized))
        return sv_ctl1_reject(s, "bad_frame", now);
    sv_ctl1_value_t root = {s->normalized, strlen(s->normalized)};
    sv_ctl1_value_t target = sv_ctl1_json_member(root, "target");
    sv_ctl1_value_t method = sv_ctl1_json_member(root, "method");
    sv_ctl1_value_t args = sv_ctl1_json_member(root, "args");
    uint32_t id;
    bool local = equals(target, "\"ESP32P4\"");
    if(!local && !equals(target, "\"RX\"") && !equals(target, "\"TX\""))
        return sv_ctl1_reject(s, target.size ? "unsupported_target" : "bad_request", now);
    if(!sv_ctl1_json_uint(sv_ctl1_json_member(root, "id"), &id) || !id || !method_valid(method))
        return sv_ctl1_reject(s, "bad_request", now);

    const char *code = NULL;
    if(sv_ctl1_json_count(root) != 4 || !args.size || *args.text != '{') code = "bad_request";
    if(code) {
        error(s->transient, id, target, method, code);
        return s->transient;
    }
    const sv_ctl1_method_t *entry = NULL;
    bool known_method = false;
    for(size_t i = 0; i < device->method_count; ++i) {
        const sv_ctl1_method_t *candidate = &device->methods[i];
        if(!candidate->handle) continue;
        if(method.size != strlen(candidate->name) + 2 ||
           memcmp(method.text + 1, candidate->name, method.size - 2) != 0) continue;
        known_method = true;
        if(target.size == strlen(candidate->target) + 2 &&
           memcmp(target.text + 1, candidate->target, target.size - 2) == 0) {
            entry = candidate;
            break;
        }
    }
    bool hello = entry && entry->handle == sv_ctl1_hello;
    if(!s->ready && !(hello && id == 1)) {
        error(s->transient, id, target, method, "unavailable");
        return s->transient;
    }
    if(s->worker && s->ticket.id == id) {
        if(strcmp(s->inflight_request, s->normalized) == 0) return NULL;
        error(s->transient, id, target, method, "id_reused");
        return s->transient;
    }
    for(unsigned i = 0; i < 8; ++i) {
        if(s->cache[i].id != id) continue;
        if(strcmp(s->cache[i].request, s->normalized) == 0) return s->cache[i].reply;
        error(s->transient, id, target, method, "id_reused");
        return s->transient;
    }
    if(id <= s->high_id) {
        error(s->transient, id, target, method, "expired_id");
        return s->transient;
    }
    s->high_id = id;
    /* A waiting read occupies its own reply slot. An action may still reserve the other. */
    bool capacity = entry && entry->timeout_ms ? waiting_replies < SV_CTL1_REPLY_SLOTS : waiting_replies == 0;
    if(!capacity) code = "busy";
    else if(!entry) code = known_method ? "unsupported_target" : "unsupported_method";
    else if(hello && id != 1) code = "invalid_argument";
    else if(entry->timeout_ms != 0) {
        if(s->worker) code = "busy";
        else if(!device->worker) code = "unavailable";
        else {
            s->timeout_ms = entry->timeout_ms;
            s->ticket = (sv_ctl1_ticket_t){s->generation, id, now};
            strcpy(s->inflight_request, s->normalized);
            s->worker = device->worker;
            s->worker_handle = entry->handle;
            code = s->worker->start(device, entry, s->ticket, args);
            if(!code) return NULL;
            s->worker = NULL;
            s->worker_handle = NULL;
        }
    } else {
        code = entry->handle(device, args, s->transient, sizeof(s->transient));
        if(hello && !code) s->ready = true;
    }
    return finish(s, id, s->normalized, code);
}
