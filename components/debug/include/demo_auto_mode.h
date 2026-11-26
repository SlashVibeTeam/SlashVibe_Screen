#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Tick function to be called from main LVGL timer
 *
 * Must be called from within LVGL context (already holding display lock)
 */
void demo_auto_mode_tick(uint32_t now_ms);

/**
 * @brief Request to start automatic demo mode
 *
 * Safe to call from any task. Actual start happens on next tick.
 */
void demo_auto_mode_start(void);

/**
 * @brief Request to stop automatic demo mode
 *
 * Safe to call from any task. Actual stop happens on next tick.
 */
void demo_auto_mode_stop(void);

/**
 * @brief Check if auto mode is running
 */
bool demo_auto_mode_is_running(void);

/**
 * @brief Force trigger demo update (for testing)
 */
void demo_auto_mode_force_update(void);

#ifdef __cplusplus
}
#endif
