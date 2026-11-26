#pragma once

#include <stdbool.h>

typedef struct sv_hostlink_receiver sv_hostlink_receiver_t;

typedef struct {
    const sv_hostlink_receiver_t *receiver;
    bool task_navigation;
} sv_hostlink_app_config_t;
