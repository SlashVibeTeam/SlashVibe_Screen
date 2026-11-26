#include "sv_ctl1_stream.h"

#include <string.h>
#include <stdio.h>
#include <inttypes.h>

enum { REPLY_DEADLINE_MS = 250 };

void sv_ctl1_stream_reset(sv_ctl1_stream_t *s, const sv_ctl1_device_t *device,
                          const sv_ctl1_transport_t *transport)
{
    s->generation = transport->generation();
    sv_ctl1_session_reset(&s->session, s->generation);
    s->head = s->count = 0;
    s->quarantined = false;
    s->event_sequence = 0;
    s->device = *device;
    s->transport = transport;
}

static void quarantine(sv_ctl1_stream_t *s)
{
    s->quarantined = true;
    sv_ctl1_session_reset(&s->session, s->generation);
    s->count = 0;
}

static void flush(sv_ctl1_stream_t *s, uint32_t now)
{
    while(s->count) {
        sv_ctl1_reply_t *reply = &s->pending[s->head];
        if(s->generation != s->transport->generation() || s->quarantined) return;
        sv_ctl1_tx_result_t result = SV_CTL1_TX_FAILED;
        if(now - reply->ready_ms < REPLY_DEADLINE_MS) {
            result = s->transport->try_frame(reply->wire, reply->length, s->generation);
            if(result == SV_CTL1_TX_BUSY) return;
        }
        if(result != SV_CTL1_TX_SENT) ++s->tx_failures;
        if(result == SV_CTL1_TX_PARTIAL) {
            /* Short write: retire this binding until the CDC disconnect callback. */
            quarantine(s);
            return;
        }
        s->head = (s->head + 1) % SV_CTL1_REPLY_SLOTS;
        --s->count;
        if(s->count) now = s->transport->now_ms();
    }
}

static void enqueue(sv_ctl1_stream_t *s, const char *wire, uint32_t now)
{
    if(!wire) return;
    if(s->count >= SV_CTL1_REPLY_SLOTS - (s->session.worker ? 1U : 0U)) {
        ++s->tx_failures;
        quarantine(s); /* Even the overload reply cannot be queued on this binding. */
        return;
    }
    sv_ctl1_reply_t *reply = &s->pending[(s->head + s->count) % SV_CTL1_REPLY_SLOTS];
    reply->length = strlen(wire);
    memcpy(reply->wire, wire, reply->length);
    reply->ready_ms = now;
    ++s->count;
    flush(s, now);
}

static void progress(sv_ctl1_stream_t *s)
{
    uint32_t now = s->transport->now_ms();
    flush(s, now);
    if(!s->quarantined && s->generation == s->transport->generation()) {
        const char *reply = sv_ctl1_poll_action(&s->session, now);
        if(reply) enqueue(s, reply, s->transport->now_ms());
    }
}

void sv_ctl1_stream_receive(sv_ctl1_stream_t *s, const uint8_t *data, size_t size, uint32_t now)
{
    if(s->quarantined || s->generation != s->transport->generation()) return;
    progress(s);
    if(s->quarantined || s->generation != s->transport->generation()) return;

    const char *reply;
    if(!data || !size || size > SV_CTL1_JSON_MAX || memchr(data, 0, size)) {
        reply = sv_ctl1_reject(&s->session, "bad_frame", now);
    } else {
        memcpy(s->request_json, data, size);
        s->request_json[size] = 0;
        reply = sv_ctl1_request(&s->session, s->request_json, &s->device, now, s->count);
    }
    enqueue(s, reply, s->transport->now_ms());
}

bool sv_ctl1_stream_poll(sv_ctl1_stream_t *s)
{
    progress(s);
    return s->count != 0;
}

bool sv_ctl1_stream_try_event(sv_ctl1_stream_t *s, const char *target, const char *method, const char *body)
{
    if(!s->session.ready || s->count || s->session.worker || s->quarantined ||
       s->generation != s->transport->generation()) return false;
    uint32_t seq = s->event_sequence == UINT32_MAX ? 1 : s->event_sequence + 1;
    int n = snprintf(s->session.transient, sizeof(s->session.transient),
                     "{\"id\":0,\"target\":\"%s\",\"method\":\"%s\",\"seq\":%" PRIu32 ",\"event\":%s}",
                     target, method, seq, body);
    if(n < 0 || (size_t)n > SV_CTL1_JSON_MAX) return false;
    sv_ctl1_tx_result_t result = s->transport->try_frame(s->session.transient, (size_t)n, s->generation);
    if(result == SV_CTL1_TX_SENT) {
        s->event_sequence = seq;
        return true;
    }
    if(result != SV_CTL1_TX_BUSY) ++s->tx_failures;
    if(result == SV_CTL1_TX_PARTIAL) quarantine(s);
    return false;
}
