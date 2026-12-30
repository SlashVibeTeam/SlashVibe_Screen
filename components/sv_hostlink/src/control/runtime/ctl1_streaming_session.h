#pragma once

#include "slashvibe_mic_control_runtime.h"

/* Single CDC reader checks whether the action worker needs a cleanup turn.
 * A pending exit fences new mutations; neither call performs I/O. */
void sv_ctl1_streaming_poll_cleanup(void);
bool sv_ctl1_streaming_imu_blocked(void);
bool sv_ctl1_streaming_cleanup_pending(void);
bool sv_ctl1_streaming_cleanup_due(void);
uint32_t sv_ctl1_streaming_cleanup_failures(void);
/* CDC owner. Capture queue-time identity. These functions must not block. */
void sv_ctl1_streaming_bind_command(uint32_t generation);
/* Reader only. Always reset on close or disconnect. Only a successful matching
 * OPEN reply can authorize a new stream. */
void sv_ctl1_streaming_reset_imu_delivery(void);
void sv_ctl1_streaming_note_open_result(uint32_t id, bool uncertain);
bool sv_ctl1_streaming_open_ack_sent(const char *wire, size_t length);

/* Worker only. The request and any ownership probes share the same deadline.
 * A cleanup turn cannot overlap a new command or a second controller. */
void sv_ctl1_streaming_cleanup(void);
bool sv_ctl1_streaming_command_current(void);
const char *sv_ctl1_streaming_prepare_command(uint8_t action,
                                             const slashvibe_mic_exchange_context_t *ctx);
void sv_ctl1_streaming_open_unknown(void);
void sv_ctl1_streaming_finish_command(uint8_t action, uint8_t arg, uint16_t value);
