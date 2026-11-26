#pragma once

#include <stddef.h>
#include <stdint.h>

#include "slashvibe_app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

void sv_ui_metric_format_compact_count(char *buf, size_t size, int64_t milli);
void sv_ui_metric_format_provider_label(char *buf,
                                        size_t size,
                                        const sv_app_metric_t *metric);

#ifdef __cplusplus
}
#endif
