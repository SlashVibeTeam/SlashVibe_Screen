#pragma once

#include "sv_ctl1_session.h"

extern const sv_ctl1_worker_t sv_ctl1_action_worker;
/* Worker owner: claim at most one queued action and publish its terminal. */
void sv_ctl1_worker_run_one(void);
/* Check whether a TX operation occupies the worker. Only the running handler
 * can obtain its connection and absolute deadline. */
bool sv_ctl1_tx_active(void);
bool sv_ctl1_worker_ticket(sv_ctl1_ticket_t *ticket, uint32_t *deadline_ms);
