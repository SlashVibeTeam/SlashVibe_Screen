#pragma once

#include "esp_err.h"

#include "slashvibe_display_raw_command.h"
#include "slashvibe_main_demo_command.h"
#include "slashvibe_main_lcd_command.h"
#include "slashvibe_main_start_command.h"
#include "slashvibe_main_video_command.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const slashvibe_main_start_command_io_t *start;
    const slashvibe_display_raw_command_io_t *raw;
    const slashvibe_main_demo_command_io_t *demo;
    const slashvibe_main_video_command_io_t *video;
    const slashvibe_main_lcd_command_io_t *runtime;
} slashvibe_main_command_io_t;

typedef struct {
    const slashvibe_main_start_command_ops_t *start;
    const slashvibe_display_raw_command_ops_t *raw;
    const slashvibe_main_demo_command_ops_t *demo;
    const slashvibe_main_video_command_ops_t *video;
    const slashvibe_main_lcd_command_ops_t *runtime;
} slashvibe_main_command_ops_t;

esp_err_t slashvibe_main_command_handle(const char *arg,
                                        const char *default_profile,
                                        const slashvibe_main_command_io_t *io,
                                        const slashvibe_main_command_ops_t *ops,
                                        void *user_ctx);

#ifdef __cplusplus
}
#endif
