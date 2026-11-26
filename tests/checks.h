#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

/* Test internal interface. deadline_us comes from P4 monotonic clock; the result is held by the caller.
 * Audio and input playback are executed serially by the same background test caller, and cannot wait in the UI task.
 * Do not initialize or close the BSP port, and do not force the end of the application's recording/p playback session. */
typedef struct {
    uint32_t expected_count;
    uint32_t count;
    uint32_t epoch;
    uint32_t request_id;
    uint32_t first_sequence;
    uint32_t last_sequence;
    uint64_t display_fence;
    uint64_t display_submission;
    float level;
    esp_err_t cleanup_error;
} sv_smoke_result_t;

esp_err_t sv_smoke_pcm_check(int64_t deadline_us, sv_smoke_result_t *out);
esp_err_t sv_smoke_speaker_check(int64_t deadline_us, sv_smoke_result_t *out);
/* Cleanup only applies to the session where it was executed; if it fails, the handle is retained so that the cleanup can be performed again the next time it is called. */
esp_err_t sv_smoke_audio_cleanup(void);
/* The input is normal; the UI distributor must be connected to sv_smoke_input_observe. */
esp_err_t sv_smoke_input_check(int64_t deadline_us, sv_smoke_result_t *out);

/* Draw and capture frames on the existing UI tasks; the background will wait until the timeout and will not accept late results. */
esp_err_t sv_smoke_display_check(int64_t deadline_us, sv_smoke_result_t *out);
/* A remote read-only QUERY forwarded and returned by RX; the station must have paired TX/RX. */
esp_err_t sv_smoke_rx_check(int64_t deadline_us, sv_smoke_result_t *out);

/* Check only online TX , do not list or restart the shared port. */
esp_err_t sv_smoke_pogo_check(int64_t deadline_us, sv_smoke_result_t *out);

/* The backend scheduler queries for late-flying UI tasks, and the maintenance occupied status must not be released before completion. */
bool sv_smoke_display_pending(void);
