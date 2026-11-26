#include "slashvibe_key_command.h"

#include <stdbool.h>

#include "slashvibe_key_command_output.h"
#include "slashvibe_key_command_parse.h"

enum {
    KEY_COMMAND_LOCK_TIMEOUT_MS = 50,
};

esp_err_t slashvibe_key_command_handle(const char *name,
                                       const slashvibe_key_command_io_t *io,
                                       void *user_ctx)
{
    if(name == NULL) {
        name = "";
    }
    while(*name == ' ') {
        name++;
    }

    if(slashvibe_key_command_token_equals(name, "HELP")) {
        slashvibe_key_command_emit_help(io, user_ctx);
        return ESP_OK;
    }

    uint32_t key = 0;
    esp_err_t ret = slashvibe_key_command_parse_name(name, &key);
    if(ret != ESP_OK) {
        return ret;
    }

    if(io != NULL && io->before_key != NULL) {
        io->before_key(user_ctx);
    }

    bool locked = false;
    if(io != NULL && io->lock != NULL) {
        ret = io->lock(KEY_COMMAND_LOCK_TIMEOUT_MS, user_ctx);
        if(ret != ESP_OK) {
            return ret;
        }
        locked = true;
    }

    if(io != NULL && io->handle_key != NULL) {
        io->handle_key(key, user_ctx);
    }

    if(locked && io != NULL && io->unlock != NULL) {
        io->unlock(user_ctx);
    }

    return ESP_OK;
}
