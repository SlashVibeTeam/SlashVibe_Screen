#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "slashvibe_key_command.h"
#include "slashvibe_ui_command.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Copy the parameters and callback table when submitting. If the UI is already in execution, the submission will discard the result.
 * The user_ctx in the callback must be valid before the execution ends; Dashboard provides a static callback and NULL context. */
esp_err_t slashvibe_input_command_runtime_submit_key(const char *arg,
                                                     const slashvibe_key_command_io_t *io,
                                                     void *user_ctx);
esp_err_t slashvibe_input_command_runtime_submit_ui(const char *arg,
                                                    const slashvibe_ui_command_io_t *io,
                                                    const slashvibe_ui_command_ops_t *ops,
                                                    void *user_ctx);
esp_err_t slashvibe_input_command_runtime_submit_motion(const slashvibe_ui_command_io_t *io);
bool slashvibe_input_command_runtime_is_task_list(const char *arg);
bool slashvibe_input_command_runtime_process_pending(void);
bool slashvibe_input_command_runtime_has_pending(void);

#ifdef __cplusplus
}
#endif
