#pragma once

#include "sv_ctl1_session.h"

extern const sv_ctl1_worker_t sv_ctl1_action_worker;
/* Worker owner: claim at most one queued action and publish its terminal. */
void sv_ctl1_worker_run_one(void);
