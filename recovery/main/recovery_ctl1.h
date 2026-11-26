#pragma once
#include <stdint.h>
#include <stddef.h>

void recovery_ctl1_reset(void);
void recovery_ctl1_receive(const uint8_t *data, size_t size);
void recovery_ctl1_poll(void);
