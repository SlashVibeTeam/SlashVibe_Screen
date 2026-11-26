#ifndef AURORA_TEST_CONTROL_H
#define AURORA_TEST_CONTROL_H

#include <stdbool.h>

#include "lvgl.h"

/* Both engineering demonstration control and tick are executed in the UI task, following the existing SLASHVIBE_AURORA_TEST selection. */
enum {
    AURORA_TEST_FRAME_PERIOD_MS = 16,
};

void aurora_test_create_overlay(lv_obj_t *screen);
bool aurora_test_auto_cycle_enabled(void);
void aurora_test_set_auto_cycle(bool enabled);
void aurora_test_note_manual_control(void);
void aurora_test_set_amplitude_scale(float scale);
float aurora_test_get_amplitude_scale(void);
void aurora_test_set_audio_enabled(bool enabled);
bool aurora_test_audio_enabled(void);
void aurora_test_set_audio_level_override(bool enabled, float level);
bool aurora_test_audio_level_override_enabled(void);
float aurora_test_get_audio_level_override(void);
void aurora_test_set_wake_active(bool active);
void aurora_test_timer_cb(lv_timer_t *timer);

#endif
