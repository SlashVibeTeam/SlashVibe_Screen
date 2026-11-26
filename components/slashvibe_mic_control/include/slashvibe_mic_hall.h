#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* AC710 UUID S compatibility: four-byte radio messages, default range only. */
enum { SLASHVIBE_MIC_HALL_QUERY, SLASHVIBE_MIC_HALL_START, SLASHVIBE_MIC_HALL_CANCEL };
typedef struct {
    uint16_t transaction;
    uint8_t result, state, position;
    bool calibrated, sample_valid;
} slashvibe_mic_hall_snapshot_t;
typedef struct {
    uint16_t transaction;
    uint8_t result, flags;
    bool result_seen, flags_seen, invalid;
} slashvibe_mic_hall_reply_t;

bool slashvibe_mic_hall_request(uint16_t transaction, uint8_t operation, uint8_t payload[4]);
void slashvibe_mic_hall_reply_init(slashvibe_mic_hall_reply_t *reply, uint16_t transaction);
void slashvibe_mic_hall_reply_feed(slashvibe_mic_hall_reply_t *reply,
                                  const uint8_t *payload, size_t length);
bool slashvibe_mic_hall_reply_snapshot(const slashvibe_mic_hall_reply_t *reply,
                                      slashvibe_mic_hall_snapshot_t *snapshot);

/* AC710 remote settings v2. UART sequence is deliberately absent. */
enum { SLASHVIBE_REMOTE_QUERY, SLASHVIBE_REMOTE_START, SLASHVIBE_REMOTE_RANGE,
       SLASHVIBE_REMOTE_STREAM, SLASHVIBE_REMOTE_LED };
typedef struct {
    slashvibe_mic_hall_snapshot_t hall;
    uint16_t flags, normalized_mv, baseline_mv, range_mv, physical_mv, raw_adc, supply_mv;
    uint32_t device_time_ms, received_ms;
    uint8_t sample_sequence;
} slashvibe_mic_remote_snapshot_t;
typedef struct {
    uint16_t values[9], seen;
    uint8_t token, operation;
    bool invalid, tracking;
    uint32_t started_ms, activity_ms;
} slashvibe_mic_remote_collector_t;
bool slashvibe_mic_remote_request(uint8_t token, uint8_t operation, uint16_t value, uint8_t payload[4]);
void slashvibe_mic_remote_reply_init(slashvibe_mic_remote_collector_t *r, uint8_t token, uint8_t operation);
void slashvibe_mic_remote_reply_feed(slashvibe_mic_remote_collector_t *r, const uint8_t *p, size_t length);
bool slashvibe_mic_remote_reply_snapshot(const slashvibe_mic_remote_collector_t *r, slashvibe_mic_remote_snapshot_t *out);
bool slashvibe_mic_remote_sample_feed(slashvibe_mic_remote_collector_t *r, const uint8_t *p, size_t length,
    uint32_t now, slashvibe_mic_remote_snapshot_t *out);
