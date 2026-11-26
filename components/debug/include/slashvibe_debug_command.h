#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_debug_command_emit_cb_t)(const char *line, void *user_ctx);
typedef esp_err_t (*slashvibe_debug_hall_reply_cb_t)(const char *line, uint32_t generation,
                                                    void *user_ctx);
typedef struct slashvibe_debug_command_io {
    slashvibe_debug_command_emit_cb_t emit;
    /* The remote maintenance response is sent via the original connection level, without creating a second writer. */
    slashvibe_debug_hall_reply_cb_t hall_reply;
} slashvibe_debug_command_io_t;

/* Local distribution identifiers are not encoded on the line, nor do they indicate device capabilities. */
typedef enum {
    SV_DEBUG_DEVICE, SV_DEBUG_HOSTLINK, SV_DEBUG_BOOT, SV_DEBUG_BEEP,
    SV_DEBUG_HALL, SV_DEBUG_LED, SV_DEBUG_TXUSB, SV_DEBUG_APPLICATION,
    SV_DEBUG_AURORA, SV_DEBUG_PSRAM, SV_DEBUG_MAIN, SV_DEBUG_LCD,
    SV_DEBUG_BLEND, SV_DEBUG_FADE, SV_DEBUG_RESTART, SV_DEBUG_HELP,
} sv_debug_command_kind_t;

typedef struct {
    /* Synchronous calls; the command is only valid during the call. Background operations copy parameters and submit them with boundaries. */
    esp_err_t (*execute)(sv_debug_command_kind_t kind, const char *command,
                         const slashvibe_debug_command_io_t *io, void *user_ctx);
    bool aurora_enabled;
} slashvibe_debug_command_ops_t;

/* Preserve the original semantics of each command: "entry processed" is not equal to "backend operation" or "OTA" is successful. */
esp_err_t slashvibe_debug_command_handle(const char *line,
                                         const slashvibe_debug_command_io_t *io,
                                         const slashvibe_debug_command_ops_t *ops,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
