#include "slashvibe_feedback_runtime.h"

#include "sv_sound_feedback.h"
#include "esp_log.h"

void sv_feedback_runtime_capture_suppression(
    sv_feedback_suppression_t *suppression)
{
    if(suppression == NULL) return;
    *suppression = sv_sound_feedback_suppression_read();
}

bool sv_feedback_runtime_request(sv_feedback_service_t *service,
                                 const sv_feedback_request_t *request,
                                 uint32_t now_ms)
{
    sv_feedback_suppression_t suppression;
    sv_feedback_runtime_capture_suppression(&suppression);
    return sv_feedback_service_request(service, request, now_ms, &suppression);
}

void sv_feedback_runtime_process(sv_feedback_service_t *service)
{
    sv_feedback_request_t request;
    if(!sv_feedback_service_take_next(service, &request)) return;

    sv_feedback_suppression_t suppression;
    sv_feedback_runtime_capture_suppression(&suppression);
    if(sv_feedback_suppression_is_active(&suppression)) return;
    (void)sv_sound_feedback_request(request.cue);
}
