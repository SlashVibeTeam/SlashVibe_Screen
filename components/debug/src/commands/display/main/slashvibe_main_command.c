#include "slashvibe_main_command.h"

#include <string.h>

esp_err_t slashvibe_main_command_handle(const char *arg,
                                        const char *default_profile,
                                        const slashvibe_main_command_io_t *io,
                                        const slashvibe_main_command_ops_t *ops,
                                        void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(strcmp(arg, "START") == 0 || strncmp(arg, "START ", 6) == 0) {
        return slashvibe_main_start_command_handle(arg,
                                                   default_profile,
                                                   io != NULL ? io->start : NULL,
                                                   ops != NULL ? ops->start : NULL,
                                                   user_ctx);
    }
    if(strncmp(arg, "RAW ", 4) == 0 || strncmp(arg, "READ ", 5) == 0) {
        return slashvibe_display_raw_command_handle("MAIN",
                                                    arg,
                                                    io != NULL ? io->raw : NULL,
                                                    ops != NULL ? ops->raw : NULL,
                                                    user_ctx);
    }
    if(strncmp(arg, "DEMO", 4) == 0) {
        return slashvibe_main_demo_command_handle(arg,
                                                  io != NULL ? io->demo : NULL,
                                                  ops != NULL ? ops->demo : NULL,
                                                  user_ctx);
    }
    if(strncmp(arg, "VMODE ", 6) == 0 || strncmp(arg, "STREAM ", 7) == 0) {
        return slashvibe_main_video_command_handle(arg,
                                                   io != NULL ? io->video : NULL,
                                                   ops != NULL ? ops->video : NULL,
                                                   user_ctx);
    }

    return slashvibe_main_lcd_command_handle(arg,
                                             io != NULL ? io->runtime : NULL,
                                             ops != NULL ? ops->runtime : NULL,
                                             user_ctx);
}
