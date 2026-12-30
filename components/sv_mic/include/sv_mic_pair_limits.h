#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#if CONFIG_SLASHVIBE_TX_HALL
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_DEFAULT_MV 15u
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV 3290u
#else
/* Without Hall support both TX and RX reserve a zero range in START. */
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_DEFAULT_MV 0u
#define SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV 0u
#endif
