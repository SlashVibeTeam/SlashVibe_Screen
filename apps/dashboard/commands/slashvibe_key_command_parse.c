#include "slashvibe_key_command_parse.h"

#include <ctype.h>

#include "lvgl.h"
#include "motion_demo.h"
#include "slashvibe_dashboard_joystick_hold.h"

bool slashvibe_key_command_token_equals(const char *lhs, const char *rhs)
{
    if(lhs == NULL || rhs == NULL) {
        return false;
    }

    while(*lhs != '\0' && *rhs != '\0') {
        if(toupper((unsigned char)*lhs) != toupper((unsigned char)*rhs)) {
            return false;
        }
        lhs++;
        rhs++;
    }
    return *lhs == '\0' && *rhs == '\0';
}

esp_err_t slashvibe_key_command_parse_name(const char *name, uint32_t *out_key)
{
    if(out_key == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if(slashvibe_key_command_token_equals(name, "UP") || slashvibe_key_command_token_equals(name, "U")) {
        *out_key = LV_KEY_UP;
    } else if(slashvibe_key_command_token_equals(name, "DOWN") ||
              slashvibe_key_command_token_equals(name, "D")) {
        *out_key = LV_KEY_DOWN;
    } else if(slashvibe_key_command_token_equals(name, "LEFT") ||
              slashvibe_key_command_token_equals(name, "L")) {
        *out_key = LV_KEY_LEFT;
    } else if(slashvibe_key_command_token_equals(name, "RIGHT") ||
              slashvibe_key_command_token_equals(name, "RGT")) {
        *out_key = LV_KEY_RIGHT;
    } else if(slashvibe_key_command_token_equals(name, "ENTER") ||
              slashvibe_key_command_token_equals(name, "OK")) {
        *out_key = LV_KEY_ENTER;
    } else if(slashvibe_key_command_token_equals(name, "ADD") ||
              slashvibe_key_command_token_equals(name, "+")) {
        *out_key = MOTION_DEMO_KEY_ADD;
    } else if(slashvibe_key_command_token_equals(name, "DELETE") ||
              slashvibe_key_command_token_equals(name, "DEL")) {
        *out_key = MOTION_DEMO_KEY_DELETE;
    } else if(slashvibe_key_command_token_equals(name, "STATUS") ||
              slashvibe_key_command_token_equals(name, "S")) {
        *out_key = MOTION_DEMO_KEY_STATUS;
    } else if(slashvibe_key_command_token_equals(name, "NEXT") ||
              slashvibe_key_command_token_equals(name, "N")) {
        *out_key = MOTION_DEMO_KEY_NEXT_PENDING;
    } else if(slashvibe_key_command_token_equals(name, "APPROVE") ||
              slashvibe_key_command_token_equals(name, "A")) {
        *out_key = MOTION_DEMO_KEY_APPROVE;
    } else if(slashvibe_key_command_token_equals(name, "REJECT")) {
        *out_key = MOTION_DEMO_KEY_REJECT;
    } else if(slashvibe_key_command_token_equals(name, "ESCAPE") ||
              slashvibe_key_command_token_equals(name, "ESC")) {
        *out_key = MOTION_DEMO_KEY_ESCAPE;
    } else if(slashvibe_key_command_token_equals(name, "SKIP")) {
        *out_key = SLASHVIBE_DASHBOARD_KEY_SKIP;
    } else if(slashvibe_key_command_token_equals(name, "HOLD DOWN")) {
        *out_key = SLASHVIBE_DASHBOARD_KEY_HOLD_DOWN;
    } else if(slashvibe_key_command_token_equals(name, "HOLD UP")) {
        *out_key = SLASHVIBE_DASHBOARD_KEY_HOLD_UP;
    } else if(slashvibe_key_command_token_equals(name, "HOLD STOP")) {
        *out_key = SLASHVIBE_DASHBOARD_KEY_HOLD_STOP;
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}
