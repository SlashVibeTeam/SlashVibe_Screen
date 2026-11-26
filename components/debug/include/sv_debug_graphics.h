#pragma once
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*sv_debug_graphics_emit_t)(const char *line, void *reply_context);
typedef esp_err_t (*sv_debug_graphics_handler_t)(const char *command,
    sv_debug_graphics_emit_t emit, void *reply_context);

/* It is called serially by a unique CDC command processor; module, handler, and command must be valid.
 * The handler runs on the existing UI task and uses emit to temporarily store up to two lines of response. It does not directly send USB.
 * The `command` is copied by value, and the `handler` and the operation table it references must have a static lifecycle.
 * The 1s UI wait time and the 100 ms single-line sending limit will be preserved. The response buffer will not be reused before the late callback exits.
 * Return the command execution result; transmission failures will be logged by maintenance, and responses from old connections will not be sent across connections. */
esp_err_t sv_debug_graphics_execute(const char *module,
    sv_debug_graphics_handler_t handler, const char *command);

#ifdef __cplusplus
}
#endif
