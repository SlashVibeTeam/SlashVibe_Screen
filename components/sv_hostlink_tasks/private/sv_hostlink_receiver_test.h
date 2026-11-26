#pragma once

#include "sv_hostlink_task_receiver.h"
#include "slashvibe_task_pool.h"

void sv_hostlink_tasks_test_bind(const sv_task_pool_t *pool, slashvibe_card_state_t *selected,
                                 slashvibe_cards_state_t *cards);
