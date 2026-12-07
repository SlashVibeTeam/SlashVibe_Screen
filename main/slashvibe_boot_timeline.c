#include "sv_debug_usb.h"
#include "slashvibe_boot_timeline.h"

#include <string.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"

#include "usb_device_diag.h"

static const char *const stages[] = {
    "pogo_ready", "services_prepared", "health_ready", "early_usb_ready", "display_start",
    "boot_visible", "usb_ready", "services_ready", "ui_ready", "display_unavailable",
    "streaming_bound", "streaming_unavailable",
};
enum { STAGE_COUNT = sizeof(stages) / sizeof(stages[0]) };
typedef struct {
    uint64_t elapsed_ms;
    uint64_t delta_ms;
} stage_time_t;
static stage_time_t times[STAGE_COUNT];
static uint8_t order[STAGE_COUNT];
static size_t count;
static int64_t started_us;
static int64_t previous_us;
static portMUX_TYPE timeline_mux = portMUX_INITIALIZER_UNLOCKED;

void sv_boot_timeline_reset(void)
{
    taskENTER_CRITICAL(&timeline_mux);
    started_us = previous_us = esp_timer_get_time();
    count = 0;
    taskEXIT_CRITICAL(&timeline_mux);
}

void sv_boot_timeline_mark(const char *stage)
{
    for(size_t i = 0; stage && i < STAGE_COUNT; ++i) {
        if(strcmp(stage, stages[i]) != 0) continue;
        taskENTER_CRITICAL(&timeline_mux);
        for(size_t j = 0; j < count; ++j) {
            if(order[j] == i) {
                taskEXIT_CRITICAL(&timeline_mux);
                return;
            }
        }
        const int64_t now = esp_timer_get_time();
        times[i] = (stage_time_t){(now - started_us) / 1000, (now - previous_us) / 1000};
        order[count++] = i;
        previous_us = now;
        taskEXIT_CRITICAL(&timeline_mux);
        return;
    }
}

void sv_boot_timeline_report(void)
{
    stage_time_t snapshot[STAGE_COUNT];
    uint8_t stage_order[STAGE_COUNT];
    taskENTER_CRITICAL(&timeline_mux);
    const size_t n = count;
    memcpy(snapshot, times, sizeof(times));
    memcpy(stage_order, order, n);
    taskEXIT_CRITICAL(&timeline_mux);
    for(size_t i = 0; i < n; ++i) {
        const size_t stage = stage_order[i];
        char line[128];
        snprintf(line, sizeof(line), "SVDBG:BOOT_TIME stage=%s elapsed_ms=%llu delta_ms=%llu",
                 stages[stage], (unsigned long long)snapshot[stage].elapsed_ms,
                 (unsigned long long)snapshot[stage].delta_ms);
        if(!sv_debug_usb_reply(line)) break;
    }
}
