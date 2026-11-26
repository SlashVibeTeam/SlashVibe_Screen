#pragma once

#include "lvgl.h"

bool task_reader_create(lv_obj_t *parent);
bool task_reader_refresh(void);
void task_reader_update(bool fade_active, bool overlay_allowed);
