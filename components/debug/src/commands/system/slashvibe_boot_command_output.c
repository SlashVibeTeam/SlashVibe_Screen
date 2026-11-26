#include "slashvibe_boot_command_output.h"

#include <stdio.h>

static void boot_command_emit(const slashvibe_boot_command_io_t *io,
                              void *user_ctx,
                              const char *line)
{
    if(io != NULL && io->emit != NULL) {
        io->emit(line, user_ctx);
    }
}

static const char *boot_command_mode_class(uint32_t low_nibble)
{
    if((low_nibble & 0x8U) == 0x8U) {
        return "SPI_FAST_FLASH_BOOT";
    }
    if((low_nibble & 0xcU) == 0x0U) {
        return "JOINT_DOWNLOAD_BOOT";
    }
    if(low_nibble == 0x6U) {
        return "SPI_DOWNLOAD_BOOT";
    }
    if(low_nibble == 0x7U) {
        return "DIAGNOSTIC_UART0_DOWNLOAD_BOOT";
    }
    if(low_nibble == 0x4U) {
        return "LEGACY_SPI_BOOT";
    }
    if(low_nibble == 0x5U) {
        return "ATE_ANALOG_MODE";
    }
    return "UNKNOWN";
}

void slashvibe_boot_command_emit_status(const slashvibe_boot_command_status_t *status,
                                        const slashvibe_boot_command_io_t *io,
                                        void *user_ctx)
{
    if(status == NULL) {
        return;
    }

    const uint32_t low = status->strap & 0xfU;
    char line[192];
    snprintf(line,
             sizeof(line),
             "SVDBG:BOOT strap=0x%lx low=0x%lx class=%s GPIO35=%d GPIO36=%d GPIO37=%d GPIO38=%d",
             (unsigned long)status->strap,
             (unsigned long)low,
             boot_command_mode_class(low),
             status->gpio35,
             status->gpio36,
             status->gpio37,
             status->gpio38);
    boot_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_boot_command_unknown(const char *cmd,
                                         const slashvibe_boot_command_io_t *io,
                                         void *user_ctx)
{
    char line[256];
    snprintf(line, sizeof(line), "SVDBG:UNKNOWN BOOT %s", cmd != NULL ? cmd : "");
    boot_command_emit(io, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}
