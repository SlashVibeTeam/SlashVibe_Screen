#include <stdatomic.h>
#include "demo_auto_mode.h"
#include "motion_demo.h"
#include "bsp/display.h"
#include "esp_log.h"

static const char *TAG = "demo_auto";

static atomic_bool s_running = false;
static bool s_start_requested = false;
static bool s_stop_requested = false;
static uint32_t s_phase = 0;
static uint32_t s_sub_phase = 0;
static uint32_t s_last_tick_ms = 0;
static uint32_t s_pending_key = 0;  // Pending key to send to motion_demo

// Called from main.c LVGL tick timer (already inside LVGL context)
void demo_auto_mode_tick(uint32_t now_ms)
{
    // Handle start request
    if (s_start_requested && !s_running) {
        s_start_requested = false;
        s_running = true;
        s_phase = 0;
        s_sub_phase = 0;
        s_last_tick_ms = now_ms;
        s_pending_key = 0;
        ESP_LOGI(TAG, "Auto demo started - motion_demo will cycle through states");
        return;
    }

    // Handle stop request
    if (s_stop_requested && s_running) {
        s_stop_requested = false;
        s_running = false;
        s_pending_key = 0;
        ESP_LOGI(TAG, "Auto demo stopped");
        return;
    }

    // Send pending key if any (do this first, before scheduling next key)
    if (s_pending_key != 0) {
        motion_demo_handle_key(s_pending_key);
        s_pending_key = 0;
        return;  // Return immediately after sending key, wait for next tick
    }

    // Run demo cycle
    if (!s_running) {
        return;
    }

    // Cycle every 800ms for motion demo (faster to show more animations)
    if (now_ms - s_last_tick_ms < 800) {
        return;
    }
    s_last_tick_ms = now_ms;

    s_sub_phase++;
    uint32_t cycle_pos = s_sub_phase % 20;

    // Schedule key to be sent on next tick (avoid blocking in tick callback)
    if (cycle_pos == 0) {
        s_pending_key = MOTION_DEMO_KEY_ADD;
        ESP_LOGI(TAG, "AUTO: Schedule add task");
    }
    else if (cycle_pos >= 1 && cycle_pos <= 5) {
        s_pending_key = LV_KEY_DOWN;
        ESP_LOGI(TAG, "AUTO: Schedule scroll down");
    }
    else if (cycle_pos == 8) {
        s_pending_key = LV_KEY_ENTER;
        ESP_LOGI(TAG, "AUTO: Schedule open detail");
    }
    else if (cycle_pos == 12) {
        s_pending_key = MOTION_DEMO_KEY_ESCAPE;
        ESP_LOGI(TAG, "AUTO: Schedule close detail");
    }
    else if (cycle_pos == 15) {
        s_pending_key = MOTION_DEMO_KEY_STATUS;
        ESP_LOGI(TAG, "AUTO: Schedule toggle status");
    }
    else if (cycle_pos >= 16 && cycle_pos <= 19) {
        s_pending_key = LV_KEY_UP;
        ESP_LOGI(TAG, "AUTO: Schedule scroll up");
    }
}

void demo_auto_mode_start(void)
{
    if (s_running) {
        ESP_LOGI(TAG, "Auto demo already running");
        return;
    }
    ESP_LOGI(TAG, "Auto demo start requested");
    s_start_requested = true;
}

void demo_auto_mode_stop(void)
{
    if (!s_running) {
        return;
    }
    ESP_LOGI(TAG, "Auto demo stop requested");
    s_stop_requested = true;
}

bool demo_auto_mode_is_running(void)
{
    return s_running;
}

void demo_auto_mode_force_update(void)
{
    ESP_LOGI(TAG, "Force update triggered - adding task via motion_demo");
    bsp_display_lock(0);
    motion_demo_handle_key(MOTION_DEMO_KEY_ADD);
    bsp_display_unlock();
    ESP_LOGI(TAG, "Force update complete");
}
