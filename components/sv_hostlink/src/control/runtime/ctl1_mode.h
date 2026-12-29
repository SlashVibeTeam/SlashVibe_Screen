#pragma once

#include "slashvibe_mic_control_runtime.h"

/* Single CDC reader checks whether the action worker needs a cleanup turn.
 * A pending exit fences new mutations; neither call performs I/O. */
void sv_ctl1_mode_poll(void);
bool sv_ctl1_mode_imu_blocked(void);
bool sv_ctl1_mode_pending(void);
bool sv_ctl1_mode_due(void);
uint32_t sv_ctl1_mode_failures(void);
/* CDC owner. Capture queue-time identity. These functions must not block. */
void sv_ctl1_mode_bind(uint32_t generation);
void sv_ctl1_mode_await_open(uint32_t id, bool uncertain);
bool sv_ctl1_mode_sent(const char *wire, size_t length);

/* Worker only. The request and any ownership probes share the same deadline.
 * A cleanup turn cannot overlap a new command or a second controller. */
void sv_ctl1_mode_cleanup(void);
bool sv_ctl1_mode_current(void);
const char *sv_ctl1_mode_prepare(uint8_t action, const slashvibe_mic_exchange_context_t *ctx);
void sv_ctl1_mode_finish(uint8_t action, uint8_t arg, uint16_t value);
