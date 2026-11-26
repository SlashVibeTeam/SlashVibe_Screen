#pragma once

#include <stddef.h>
#include <stdint.h>

void slashvibe_recovery_protocol_init(void);
void slashvibe_recovery_protocol_reset(uint32_t generation);
void slashvibe_recovery_protocol_consume(const uint8_t *data, size_t length, uint32_t generation);
void slashvibe_recovery_protocol_poll(void);
