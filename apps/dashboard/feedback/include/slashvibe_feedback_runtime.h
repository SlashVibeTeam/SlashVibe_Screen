#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_feedback_service.h"

void sv_feedback_runtime_capture_suppression(
    sv_feedback_suppression_t *suppression);
bool sv_feedback_runtime_request(sv_feedback_service_t *service,
                                 const sv_feedback_request_t *request,
                                 uint32_t now_ms);
void sv_feedback_runtime_process(sv_feedback_service_t *service);
