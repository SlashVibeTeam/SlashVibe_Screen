#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* AUX channels on the primary RX UART are independent of the TX USB channels
 * and the outer UART frame sequence. */
enum {
    SV_AC710_AUX_LED = 1,
    SV_AC710_AUX_IMU = 5,
    SV_AC710_AUX_HAPTIC = 6,
    SV_AC710_AUX_CONTROL_SIZE = 4,
    SV_AC710_AUX_HAPTIC_CUSTOM_SIZE = 8,
    SV_AC710_AUX_SAMPLE_SIZE = 13,
    SV_AC710_AUX_RETRY_MS = 250,
    SV_AC710_AUX_MAX_ATTEMPTS = 3,
};

enum {
    SV_AC710_AUX_IMU_GET_STREAM = 0x20,
    SV_AC710_AUX_IMU_OPEN_STREAM = 0x21,
    SV_AC710_AUX_IMU_CLOSE_STREAM = 0x22,
    SV_AC710_AUX_IMU_START_CALIBRATION = 0x23,
    SV_AC710_AUX_IMU_RECALIBRATE = 0x24,
    SV_AC710_AUX_IMU_CANCEL_CALIBRATION = 0x25,
    SV_AC710_AUX_IMU_GET_CALIBRATION = 0x26,
    SV_AC710_AUX_HAPTIC_GET_STATE = 0x30,
    SV_AC710_AUX_HAPTIC_PLAY = 0x31,
    SV_AC710_AUX_HAPTIC_STOP = 0x32,
    SV_AC710_AUX_HAPTIC_ENABLE = 0x33,
    SV_AC710_AUX_HAPTIC_PLAY_CUSTOM = 0x34,
    SV_AC710_AUX_HAPTIC_QUERY = 0xff,
    SV_AC710_AUX_LED_GET = 0x40,
    SV_AC710_AUX_LED_SET = 0x41,
    SV_AC710_AUX_GET_CURSOR = 0x4f,
};

enum {
    SV_AC710_AUX_INVALID = 0x80,
    SV_AC710_AUX_UNSUPPORTED = 0x81,
    SV_AC710_AUX_BUSY = 0x82,
    SV_AC710_AUX_HARDWARE = 0x83,
    SV_AC710_AUX_STALE = 0x84,
    SV_AC710_AUX_DISABLED = 0x85,
};

typedef struct {
    uint8_t strength, frequency_hz, duration_ms, count, interval_ms;
} sv_ac710_haptic_custom_t;

/* Validate TX limits without changing or retaining the caller's parameters. */
bool sv_ac710_haptic_custom_valid(const sv_ac710_haptic_custom_t *custom);

typedef enum {
    SV_AC710_AUX_IDLE,
    SV_AC710_AUX_WAIT,
    SV_AC710_AUX_SEND,
    SV_AC710_AUX_TIMEOUT,
} sv_ac710_aux_step_t;

typedef struct {
    uint8_t channel, action, result;
    uint16_t tid;
} sv_ac710_aux_reply_t;

typedef struct {
    uint8_t sequence, gap; /* Sample number modulo 256 and skipped periods since the last sample. */
    int16_t ax, ay, az;    /* Acceleration in mg, including gravity. */
    int16_t gx, gy, gz;    /* Hundredths of a degree per second. */
} sv_ac710_imu_sample_t;

typedef struct {
    uint32_t started_ms, sent_ms;
    uint16_t tid;
    uint8_t action, arg, attempts, tag;
    bool synced;
} sv_ac710_aux_channel_t;

/* Zero-initialize before use. The RX UART owner serializes all calls.
 * Operations never block or retain external pointers. */
typedef struct {
    sv_ac710_aux_channel_t channels[3];
    sv_ac710_haptic_custom_t custom;
    uint8_t sample_sequence;
    bool have_sample;
} sv_ac710_aux_t;

/* On disconnect, clear pending operations, transaction IDs and the sample baseline.
 * Keep rotating tags to reject late synchronization replies. */
void sv_ac710_aux_reset(sv_ac710_aux_t *s);
bool sv_ac710_aux_valid(uint8_t channel, uint8_t action, uint8_t arg);

/* Invalid arguments or a busy channel return false and preserve the current transaction.
 * For an explicit GET_CURSOR, arg is a nonzero tag. */
bool sv_ac710_aux_begin(sv_ac710_aux_t *s, uint8_t channel, uint8_t action, uint8_t arg);
/* Copy a validated custom pattern into the haptic transaction slot. */
bool sv_ac710_aux_begin_custom(sv_ac710_aux_t *s, const sv_ac710_haptic_custom_t *custom);
bool sv_ac710_aux_cursor_begin(sv_ac710_aux_t *s, uint8_t channel);
void sv_ac710_aux_cancel(sv_ac710_aux_t *s, uint8_t channel);

/* Only SEND produces four bytes for the caller to pass to the existing UART writer.
 * Synchronization and the regular action each allow up to three attempts. TIMEOUT
 * ends the operation without replaying it under a new ID. Call cancel if the write
 * fails or the outer deadline expires first. */
sv_ac710_aux_step_t sv_ac710_aux_poll(sv_ac710_aux_t *s, uint8_t channel,
                                       uint32_t now_ms, uint8_t out[4]);
/* The short poll ignores custom transactions. Use this variant with an 8-byte
 * buffer for custom playback. Only SEND yields a nonzero length (4 or 8).
 * Cursor probes can retry. Custom playback is sent at most once. */
sv_ac710_aux_step_t sv_ac710_aux_poll_request(sv_ac710_aux_t *s, uint8_t channel,
    uint32_t now_ms, uint8_t out[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE], uint16_t *length);

/* Pass only upstream control frames. A matching final result, including a TX
 * error, fills reply and returns true. Internal cursor replies allow the next
 * poll to send the requested command. For explicit queries, tid is the cursor
 * and result is the original tag. A false return leaves reply untouched. */
bool sv_ac710_aux_receive(sv_ac710_aux_t *s, uint8_t channel, const uint8_t *payload,
                          size_t length, sv_ac710_aux_reply_t *reply);

/* Pass only upstream channel 5 samples. Duplicate or invalid frames return false
 * and preserve the baseline and output. Reset the sample baseline after a long
 * pause to avoid counting the pause as lost samples. */
bool sv_ac710_aux_sample(sv_ac710_aux_t *s, const uint8_t *payload, size_t length,
                         sv_ac710_imu_sample_t *sample);
void sv_ac710_aux_sample_reset(sv_ac710_aux_t *s);

#ifdef __cplusplus
}
#endif
