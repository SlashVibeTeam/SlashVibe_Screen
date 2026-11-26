#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool slashvibe_hostlink_settings_config_handle(const uint8_t *payload,
                                                size_t payload_len,
                                                uint8_t response[36]);
bool slashvibe_hostlink_settings_config_reset_session(uint32_t timeout_ms);
