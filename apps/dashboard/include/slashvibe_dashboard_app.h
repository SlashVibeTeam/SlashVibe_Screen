#ifndef SLASHVIBE_DASHBOARD_APP_H
#define SLASHVIBE_DASHBOARD_APP_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

/* Boot-only one-shot initialization. Later calls fail closed. */
bool sv_dashboard_app_create(lv_obj_t *screen);
void sv_dashboard_app_sync_host_cards(void);
/* Bypasses the UI cadence gate and reports whether a current snapshot was read. */
bool sv_dashboard_app_reconcile_host_cards(void);
void sv_dashboard_app_tick(uint32_t now_ms);

#endif
