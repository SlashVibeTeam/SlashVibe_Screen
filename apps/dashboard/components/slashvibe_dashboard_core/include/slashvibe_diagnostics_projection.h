#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_DIAGNOSTICS_VALUE_MAX = 48,
    SV_DIAGNOSTICS_FIRMWARE_MAX = 16,
};

typedef struct {
    char frame[SV_DIAGNOSTICS_VALUE_MAX];
    char hostlink[SV_DIAGNOSTICS_VALUE_MAX];
    char snapshot[SV_DIAGNOSTICS_VALUE_MAX];
    char rx_activity[SV_DIAGNOSTICS_VALUE_MAX];
    char errors[SV_DIAGNOSTICS_VALUE_MAX];
    char firmware[SV_DIAGNOSTICS_FIRMWARE_MAX];
    uint32_t revision;
} sv_diagnostics_projection_t;

#ifdef __cplusplus
}
#endif
