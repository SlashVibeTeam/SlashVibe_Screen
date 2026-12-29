#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* Both V7 peers reserve zero in START. TX receives no Hall range setting. */
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_DEFAULT_MV 0u
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV 0u
#else
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_DEFAULT_MV 15u
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV 3290u
#endif
