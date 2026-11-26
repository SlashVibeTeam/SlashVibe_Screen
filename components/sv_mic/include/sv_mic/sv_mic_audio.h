#pragma once

#include "esp_err.h"
#include "sv_pcm_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 32 kHz mono S16, 160 samples per frame. Zero is never a valid session. */
typedef uint64_t sv_mic_pcm_session_t;
typedef enum {
    SV_MIC_PCM_NONE = 0,
    SV_MIC_PCM_USB = 2,
    SV_MIC_PCM_APPLICATION = 3,
    SV_MIC_PCM_MONITOR = 4,
} sv_mic_pcm_owner_t;

typedef struct {
    const sv_mic_pcm_frame_t *frame;
    uint64_t borrow_id;
} sv_mic_pcm_borrow_t;

/* 0..1 RMS/dBFS. Does not claim the queue or consume a frame. */
float sv_mic_audio_level(void);

/* The owner label is for diagnostics. Even two APPLICATION opens compete.
 * ESP_ERR_NOT_FINISHED means busy; ESP_ERR_INVALID_STATE means audio is unavailable. */
esp_err_t sv_mic_pcm_open(sv_mic_pcm_owner_t owner, sv_mic_pcm_session_t *session);
/* At most one outstanding borrow per session. Zero wait polls; UINT32_MAX is invalid.
 * Only ESP_OK replaces out. The samples remain valid until return. */
esp_err_t sv_mic_pcm_take(sv_mic_pcm_session_t session, uint32_t timeout_ms, sv_mic_pcm_borrow_t *out);
esp_err_t sv_mic_pcm_return(sv_mic_pcm_session_t session, sv_mic_pcm_borrow_t borrow);
/* Stop new takes immediately. A take already in progress may still deliver its
 * borrow. The queue becomes available to another opener after that borrow is returned. */
esp_err_t sv_mic_pcm_close(sv_mic_pcm_session_t session);

#ifdef __cplusplus
}
#endif
