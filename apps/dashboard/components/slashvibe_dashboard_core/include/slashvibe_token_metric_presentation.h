#pragma once

#include "slashvibe_app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    sv_host_provider_t provider;
    sv_app_token_health_t health;
    char name[40];
    char status[17];
    char value[17];
    char support_primary[24];
    char support_secondary[24];
} sv_token_metric_presentation_t;

void sv_token_metric_present(const sv_app_metric_t *metric,
                             sv_token_metric_presentation_t *presentation);
void sv_token_metric_present_empty(sv_token_metric_presentation_t *presentation);

#ifdef __cplusplus
}
#endif
