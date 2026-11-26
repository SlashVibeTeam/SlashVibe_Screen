#pragma once
#include "slashvibe_debug_command.h"
#include "slashvibe_key_command.h"
#include "slashvibe_ui_command.h"

/* The definitions and page operations related to Dashboard are exclusive to this application. */
typedef struct {
    slashvibe_debug_command_io_t output;
    const slashvibe_key_command_io_t *key;
    const slashvibe_ui_command_io_t *ui;
} sv_dashboard_debug_io_t;

typedef struct {
    const slashvibe_ui_command_ops_t *ui;
} sv_dashboard_debug_ops_t;
