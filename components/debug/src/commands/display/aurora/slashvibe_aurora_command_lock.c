#include "slashvibe_aurora_command_lock.h"

esp_err_t slashvibe_aurora_command_lock_begin(slashvibe_aurora_command_lock_t *lock,
                                              const slashvibe_aurora_command_io_t *io,
                                              uint32_t timeout_ms,
                                              void *user_ctx)
{
    if(lock == NULL) return ESP_ERR_INVALID_ARG;

    lock->locked = false;
    if(io == NULL || io->lock == NULL) {
        return ESP_OK;
    }

    esp_err_t ret = io->lock(timeout_ms, user_ctx);
    if(ret != ESP_OK) {
        return ret;
    }

    lock->locked = true;
    return ESP_OK;
}

void slashvibe_aurora_command_lock_end(slashvibe_aurora_command_lock_t *lock,
                                       const slashvibe_aurora_command_io_t *io,
                                       void *user_ctx)
{
    if(lock == NULL || !lock->locked || io == NULL || io->unlock == NULL) {
        return;
    }

    io->unlock(user_ctx);
    lock->locked = false;
}
