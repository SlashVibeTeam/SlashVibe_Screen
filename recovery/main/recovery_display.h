#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"
#include "usb_ota_events.h"

esp_err_t slashvibe_recovery_display_init(void);
void slashvibe_recovery_display_set_usb_ready(void);
bool slashvibe_recovery_display_ota_event(const usb_ota_event_t *event, void *user);
void slashvibe_recovery_display_poll(void);
void slashvibe_recovery_display_show_test(void);
void slashvibe_recovery_display_format_status(char *buffer, size_t size);
