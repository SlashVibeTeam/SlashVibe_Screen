#include "sv_hostlink_fragments.h"
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define HOSTLINK_SNAPSHOT_DATA_ATTR EXT_RAM_BSS_ATTR
#else
#define HOSTLINK_SNAPSHOT_DATA_ATTR
#endif

enum {
    SNAPSHOT_COMPLETED_CACHE_MS = 1000,
};

/* Snapshot assembly is neither DMA nor ISR data. Keeping the bounded large-reply payload
 * in internal SRAM starves the USB/control tasks that must remain responsive
 * while a large dashboard update is being assembled. */
static HOSTLINK_SNAPSHOT_DATA_ATTR
    uint8_t s_hostlink_snapshot_payload[SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MAX];
static HOSTLINK_SNAPSHOT_DATA_ATTR uint8_t s_hostlink_snapshot_received_chunks[SLASHVIBE_HOSTLINK_SNAPSHOT_CHUNK_COUNT_MAX];
static uint64_t s_snapshot_sequence;
static uint32_t s_snapshot_total_payload;
static uint16_t s_snapshot_received_count;
static bool s_snapshot_active;

static uint64_t s_completed_sequence;
static uint32_t s_completed_total_payload;
static uint32_t s_completed_at_ms;
static bool s_cached_replay;
static uint64_t s_pending_sequence;
static uint32_t s_pending_total_payload;
static void clear_active_snapshot(void)
{
    memset(s_hostlink_snapshot_received_chunks, 0, sizeof(s_hostlink_snapshot_received_chunks));
    s_snapshot_sequence = 0U;
    s_snapshot_total_payload = 0U;
    s_snapshot_received_count = 0U;
    s_snapshot_active = false;
}

static void clear_pending_snapshot(void)
{
    s_pending_sequence = 0U;
    s_pending_total_payload = 0U;
}

void sv_hostlink_fragments_reset(void)
{
    clear_active_snapshot();
    s_completed_sequence = 0U;
    s_completed_total_payload = 0U;
    s_completed_at_ms = 0U;
    s_cached_replay = false;
    clear_pending_snapshot();
}

void sv_hostlink_fragments_confirm(uint64_t sequence, uint32_t now_ms)
{
    if(sequence == 0U || sequence != s_pending_sequence) return;
    s_completed_sequence = s_pending_sequence;
    s_completed_total_payload = s_pending_total_payload;
    s_completed_at_ms = now_ms;
    s_cached_replay = false;
    clear_pending_snapshot();
}

bool sv_hostlink_fragments_abort(
    uint64_t snapshot_sequence)
{
    if(snapshot_sequence == 0U || snapshot_sequence != s_pending_sequence) return false;
    clear_pending_snapshot();
    if(s_snapshot_active && s_snapshot_sequence == snapshot_sequence) {
        clear_active_snapshot();
    }
    return true;
}

static void start_snapshot(uint64_t sequence,
                           uint32_t total_payload)
{
    clear_active_snapshot();
    s_snapshot_active = true;
    s_snapshot_sequence = sequence;
    s_snapshot_total_payload = total_payload;
}

slashvibe_hostlink_snapshot_result_t sv_hostlink_fragments_feed_hdlc(
    const uint8_t *payload, uint16_t payload_len, uint32_t now_ms, sv_hostlink_message_t *out)
{
    if(out == NULL) return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    *out = (sv_hostlink_message_t){0};
    const uint16_t header_size = SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_HEADER_SIZE;
    const uint16_t stride = SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_DATA_MAX;
    if(payload == NULL || payload_len < header_size) return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    uint64_t sequence = slashvibe_hostlink_read_le64(payload);
    uint16_t chunk_index = slashvibe_hostlink_read_le16(payload + 8U);
    uint16_t chunk_count = slashvibe_hostlink_read_le16(payload + 10U);
    uint32_t total_payload = slashvibe_hostlink_read_le32(payload + 12U);
    uint16_t chunk_len = payload_len - header_size;
    out->sequence = sequence;

    if(sequence == 0U || chunk_count == 0U ||
       chunk_index >= chunk_count || total_payload < SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MIN) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    }
    if(total_payload > SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MAX) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_TOO_LARGE;
    }
    if(chunk_count > SLASHVIBE_HOSTLINK_SNAPSHOT_CHUNK_COUNT_MAX) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    }
    /* A fixed step size ensures that the total length is uniquely determined, and the length of each section is also known. For playback, it is only necessary to check the total length and the content that has been received. */
    uint16_t expected_count = (uint16_t)(
        (total_payload + stride - 1U) /
        stride);
    uint32_t chunk_offset = (uint32_t)chunk_index * stride;
    uint32_t expected_len = total_payload - chunk_offset;
    if(expected_len > stride) {
        expected_len = stride;
    }
    if(chunk_count != expected_count || chunk_len != expected_len) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_RANGE;
    }

    if(sequence != s_completed_sequence) s_cached_replay = false;
    if(s_completed_sequence == sequence &&
       (s_cached_replay || now_ms - s_completed_at_ms <= SNAPSHOT_COMPLETED_CACHE_MS)) {
        if(total_payload != s_completed_total_payload)
            return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
        /* A replay is sent in order. Only its final fragment needs the cached ACK. */
        s_cached_replay = chunk_index + 1U < chunk_count;
        if(s_cached_replay) return SLASHVIBE_HOSTLINK_SNAPSHOT_INCOMPLETE;
        return SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE;
    }
    if(!s_snapshot_active) {
        uint64_t newest_sequence = s_pending_sequence > s_completed_sequence ?
                                   s_pending_sequence : s_completed_sequence;
        if(newest_sequence != 0U && sequence < newest_sequence) {
            return SLASHVIBE_HOSTLINK_SNAPSHOT_OLD_FRAME;
        }
        if(s_pending_sequence != 0U && sequence > s_pending_sequence) {
            clear_pending_snapshot();
        }
        start_snapshot(sequence, total_payload);
    } else if(sequence != s_snapshot_sequence) {
        if(sequence < s_snapshot_sequence) return SLASHVIBE_HOSTLINK_SNAPSHOT_OLD_FRAME;
        if(s_pending_sequence != 0U && sequence < s_pending_sequence) {
            return SLASHVIBE_HOSTLINK_SNAPSHOT_OLD_FRAME;
        }
        if(s_pending_sequence != 0U && sequence > s_pending_sequence) {
            clear_pending_snapshot();
        }
        start_snapshot(sequence, total_payload);
    } else if(total_payload != s_snapshot_total_payload) {
        clear_active_snapshot();
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER;
    }

    const uint8_t *chunk_data = payload + header_size;
    if(s_hostlink_snapshot_received_chunks[chunk_index] != 0U) {
        if(memcmp(s_hostlink_snapshot_payload + chunk_offset, chunk_data, chunk_len) != 0) {
            clear_active_snapshot();
            return SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_RANGE;
        }
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INCOMPLETE;
    }
    memcpy(s_hostlink_snapshot_payload + chunk_offset, chunk_data, chunk_len);
    s_hostlink_snapshot_received_chunks[chunk_index] = 1U;
    s_snapshot_received_count++;
    if(s_snapshot_received_count != chunk_count) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_INCOMPLETE;
    }

    s_pending_sequence = sequence;
    s_pending_total_payload = total_payload;
    out->data = s_hostlink_snapshot_payload;
    out->size = total_payload;
    clear_active_snapshot();
    return SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE;
}
