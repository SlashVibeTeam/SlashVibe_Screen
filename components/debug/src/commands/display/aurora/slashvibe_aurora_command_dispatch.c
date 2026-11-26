#include "slashvibe_aurora_command_dispatch.h"

#include "slashvibe_aurora_command_action.h"
#include "slashvibe_aurora_command_bool.h"
#include "slashvibe_aurora_command_choice.h"
#include "slashvibe_aurora_command_scalar.h"
#include "slashvibe_aurora_command_status.h"
#include "slashvibe_aurora_command_surface.h"
#include "slashvibe_command_parse.h"

esp_err_t slashvibe_aurora_command_dispatch_locked(const char *arg,
                                                   const slashvibe_aurora_command_ops_t *ops,
                                                   void *user_ctx,
                                                   bool *print_status)
{
    if(print_status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = ESP_OK;
    const char *arg_value = NULL;
    *print_status = true;

    if(slashvibe_command_token_equals(arg, "STATUS")) {
        /* Status is printed by the caller while the display state is locked. */
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "PRESET ")) != NULL) {
        ret = slashvibe_aurora_command_handle_choice(arg_value,
                                                     ops != NULL ? ops->preset_count : NULL,
                                                     ops != NULL ? ops->preset_cycle : NULL,
                                                     ops != NULL ? ops->preset_set : NULL,
                                                     user_ctx);
        *print_status = ret == ESP_OK;
        if(ret == ESP_OK) {
            slashvibe_aurora_command_note_manual_control(ops, user_ctx);
        }
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "LAYOUT ")) != NULL) {
        ret = slashvibe_aurora_command_handle_choice(arg_value,
                                                     ops != NULL ? ops->layout_count : NULL,
                                                     ops != NULL ? ops->layout_cycle : NULL,
                                                     ops != NULL ? ops->layout_set : NULL,
                                                     user_ctx);
        *print_status = ret == ESP_OK;
        if(ret == ESP_OK) {
            slashvibe_aurora_command_note_manual_control(ops, user_ctx);
        }
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "SURFACE ")) != NULL) {
        ret = slashvibe_aurora_command_handle_surface(arg_value,
                                                      ops != NULL ? ops->surface_set : NULL,
                                                      user_ctx);
        *print_status = ret == ESP_OK;
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "AUTO ")) != NULL) {
        ret = slashvibe_aurora_command_handle_bool(arg_value,
                                                   ops != NULL ? ops->auto_set : NULL,
                                                   user_ctx);
        *print_status = ret == ESP_OK;
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "WAKE ")) != NULL) {
        ret = slashvibe_aurora_command_handle_bool(arg_value,
                                                   ops != NULL ? ops->wake_set : NULL,
                                                   user_ctx);
        *print_status = ret == ESP_OK;
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "AMP ")) != NULL) {
        ret = slashvibe_aurora_command_handle_float_range(arg_value,
                                                          ops != NULL ? ops->amplitude_set : NULL,
                                                          0.1f,
                                                          3.0f,
                                                          user_ctx);
        *print_status = ret == ESP_OK;
        if(ret == ESP_OK) {
            slashvibe_aurora_command_note_manual_control(ops, user_ctx);
        }
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "SPEED ")) != NULL) {
        ret = slashvibe_aurora_command_handle_float_range(arg_value,
                                                          ops != NULL ? ops->speed_set : NULL,
                                                          0.0f,
                                                          4.0f,
                                                          user_ctx);
        *print_status = ret == ESP_OK;
        if(ret == ESP_OK) {
            slashvibe_aurora_command_note_manual_control(ops, user_ctx);
        }
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "BRIGHT ")) != NULL) {
        ret = slashvibe_aurora_command_handle_float_range(arg_value,
                                                          ops != NULL ? ops->brightness_set : NULL,
                                                          0.1f,
                                                          3.0f,
                                                          user_ctx);
        *print_status = ret == ESP_OK;
        if(ret == ESP_OK) {
            slashvibe_aurora_command_note_manual_control(ops, user_ctx);
        }
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "HUE ")) != NULL) {
        ret = slashvibe_aurora_command_handle_float(arg_value,
                                                    ops != NULL ? ops->hue_set : NULL,
                                                    user_ctx);
        *print_status = ret == ESP_OK;
        if(ret == ESP_OK) {
            slashvibe_aurora_command_note_manual_control(ops, user_ctx);
        }
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "AUDIO ")) != NULL) {
        ret = slashvibe_aurora_command_handle_bool(arg_value,
                                                   ops != NULL ? ops->audio_set : NULL,
                                                   user_ctx);
        *print_status = ret == ESP_OK;
    } else if((arg_value = slashvibe_command_prefixed_value(arg, "LEVEL ")) != NULL) {
        if(slashvibe_command_token_equals(arg_value, "AUTO") && ops != NULL && ops->level_auto != NULL) {
            ret = slashvibe_aurora_command_handle_void(ops->level_auto, user_ctx);
        } else {
            ret = slashvibe_aurora_command_handle_float_range(arg_value,
                                                              ops != NULL ? ops->level_set : NULL,
                                                              0.0f,
                                                              1.0f,
                                                              user_ctx);
            *print_status = ret == ESP_OK;
        }
    } else if(slashvibe_command_token_equals(arg, "RESET")) {
        ret = slashvibe_aurora_command_handle_void(ops != NULL ? ops->reset : NULL, user_ctx);
        *print_status = ret == ESP_OK;
    } else {
        ret = ESP_ERR_INVALID_ARG;
        *print_status = false;
    }

    return ret;
}
