#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *command_arg;
    const char *token_arg;
} slashvibe_ui_command_input_t;

slashvibe_ui_command_input_t slashvibe_ui_command_input_normalize(const char *arg);

#ifdef __cplusplus
}
#endif
