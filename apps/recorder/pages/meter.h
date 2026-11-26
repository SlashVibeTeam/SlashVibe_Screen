#pragma once
#include <stdbool.h>
#include "lvgl.h"

bool recorder_meter_create(lv_obj_t *parent);
void recorder_meter_update(bool fade_active, bool overlay_allowed);
bool recorder_meter_refresh(void);
