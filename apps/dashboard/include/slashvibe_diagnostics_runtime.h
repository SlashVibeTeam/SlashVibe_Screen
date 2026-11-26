#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_diagnostics_projection.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    sv_diagnostics_projection_t projection;
    uint32_t last_refresh_ms;
} sv_diagnostics_runtime_t;

void sv_diagnostics_runtime_init(sv_diagnostics_runtime_t *runtime);
bool sv_diagnostics_runtime_tick(sv_diagnostics_runtime_t *runtime,
                                 uint32_t now_ms);
const sv_diagnostics_projection_t *sv_diagnostics_runtime_projection(
    const sv_diagnostics_runtime_t *runtime);

#ifdef __cplusplus
}
#endif
