#include "pcm_pool.h"

#include "freertos/FreeRTOS.h"

typedef enum { AVAILABLE, TAKING, BORROWED, RETURNING } borrow_state_t;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static sv_mic_pcm_owner_t owner;
static uint64_t generation, borrow_id;
static uint32_t conflicts;
static bool closing;
static borrow_state_t state;
static sv_mic_pcm_frame_t *held;

sv_mic_pcm_owner_t sv_mic_pcm_owner(void)
{
    taskENTER_CRITICAL(&lock);
    sv_mic_pcm_owner_t result = owner;
    taskEXIT_CRITICAL(&lock);
    return result;
}

void sv_mic_pcm_prepare_idle_capture(void)
{
    taskENTER_CRITICAL(&lock);
    if(owner == SV_MIC_PCM_NONE) sv_mic_pcm_pool_limit_preroll(true);
    taskEXIT_CRITICAL(&lock);
}

uint32_t sv_mic_pcm_conflicts(void)
{
    taskENTER_CRITICAL(&lock);
    uint32_t result = conflicts;
    taskEXIT_CRITICAL(&lock);
    return result;
}

esp_err_t sv_mic_pcm_open(sv_mic_pcm_owner_t label, sv_mic_pcm_session_t *session)
{
    if(!session || label < SV_MIC_PCM_USB || label > SV_MIC_PCM_MONITOR)
        return ESP_ERR_INVALID_ARG;
    taskENTER_CRITICAL(&lock);
    esp_err_t result = ESP_OK;
    if(owner != SV_MIC_PCM_NONE) {
        ++conflicts;
        result = ESP_ERR_NOT_FINISHED;
    } else if(!sv_mic_pcm_pool_ready() || generation == UINT64_MAX) {
        result = ESP_ERR_INVALID_STATE;
    } else {
        sv_mic_pcm_pool_limit_preroll(false);
        owner = label;
        closing = false;
        borrow_id = 0;
        *session = ++generation;
    }
    taskEXIT_CRITICAL(&lock);
    return result;
}

/* Only called after the pool operation has finished. */
static void finish_borrow(void)
{
    state = AVAILABLE;
    held = NULL;
    if(closing) owner = SV_MIC_PCM_NONE;
}

esp_err_t sv_mic_pcm_take(sv_mic_pcm_session_t session, uint32_t timeout_ms, sv_mic_pcm_borrow_t *out)
{
    if(!out || !session || timeout_ms == UINT32_MAX) return ESP_ERR_INVALID_ARG;
    taskENTER_CRITICAL(&lock);
    if(owner == SV_MIC_PCM_NONE || session != generation || closing || borrow_id == UINT64_MAX) {
        taskEXIT_CRITICAL(&lock);
        return ESP_ERR_INVALID_STATE;
    }
    if(state != AVAILABLE) {
        taskEXIT_CRITICAL(&lock);
        return ESP_ERR_NOT_FINISHED;
    }
    state = TAKING;
    taskEXIT_CRITICAL(&lock);

    /* No session lock while waiting on the producer. A concurrent close only retires it. */
    sv_mic_pcm_frame_t *frame = sv_mic_pcm_pool_take(timeout_ms);
    taskENTER_CRITICAL(&lock);
    if(frame) {
        held = frame;
        state = BORROWED;
        *out = (sv_mic_pcm_borrow_t){.frame = frame, .borrow_id = ++borrow_id};
    } else {
        finish_borrow();
    }
    taskEXIT_CRITICAL(&lock);
    return frame ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t sv_mic_pcm_return(sv_mic_pcm_session_t session, sv_mic_pcm_borrow_t borrow)
{
    if(!session || !borrow.frame || !borrow.borrow_id) return ESP_ERR_INVALID_ARG;
    taskENTER_CRITICAL(&lock);
    if(owner == SV_MIC_PCM_NONE || session != generation || state != BORROWED ||
       borrow_id != borrow.borrow_id || borrow.frame != held) {
        taskEXIT_CRITICAL(&lock);
        return ESP_ERR_INVALID_STATE;
    }
    state = RETURNING;
    sv_mic_pcm_frame_t *frame = held;
    taskEXIT_CRITICAL(&lock);

    bool returned = sv_mic_pcm_pool_return(frame);
    taskENTER_CRITICAL(&lock);
    if(returned) finish_borrow();
    else state = BORROWED; /* Fail closed: the same caller can retry the receipt. */
    taskEXIT_CRITICAL(&lock);
    return returned ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t sv_mic_pcm_close(sv_mic_pcm_session_t session)
{
    if(!session) return ESP_ERR_INVALID_ARG;
    taskENTER_CRITICAL(&lock);
    if(owner == SV_MIC_PCM_NONE || session != generation || closing) {
        taskEXIT_CRITICAL(&lock);
        return ESP_ERR_INVALID_STATE;
    }
    closing = true;
    if(state == AVAILABLE) owner = SV_MIC_PCM_NONE;
    taskEXIT_CRITICAL(&lock);
    return ESP_OK;
}
