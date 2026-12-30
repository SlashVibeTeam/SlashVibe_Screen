#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "sv_mic_pair_limits.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*system_update_active)(void);
    bool (*controller_command_active)(void);
} sv_mic_pair_platform_t;
/* The startup layer's serial access to other components' occupied facts is copied; the pairing startup strategy is not changed. */
esp_err_t sv_mic_pair_configure_platform(const sv_mic_pair_platform_t *platform);

typedef enum {
    SLASHVIBE_AC710_PAIR_RUNTIME_DISABLED = 0,
    SLASHVIBE_AC710_PAIR_RUNTIME_IDLE,
    SLASHVIBE_AC710_PAIR_RUNTIME_WAIT_USB,
    SLASHVIBE_AC710_PAIR_RUNTIME_RUNNING,
    SLASHVIBE_AC710_PAIR_RUNTIME_COMPLETE,
    SLASHVIBE_AC710_PAIR_RUNTIME_ERROR,
} slashvibe_ac710_pair_runtime_state_t;

typedef enum {
    SLASHVIBE_AC710_PAIR_FAILURE_NONE = 0,
    SLASHVIBE_AC710_PAIR_FAILURE_START,
    SLASHVIBE_AC710_PAIR_FAILURE_TIMEOUT,
    SLASHVIBE_AC710_PAIR_FAILURE_TRANSPORT,
    SLASHVIBE_AC710_PAIR_FAILURE_QUEUE,
    SLASHVIBE_AC710_PAIR_FAILURE_SCREEN_OTA,
    SLASHVIBE_AC710_PAIR_FAILURE_PEER,
} slashvibe_ac710_pair_failure_t;

/* Public snapshot intentionally excludes the pairing code and wire payloads. */
typedef struct {
    slashvibe_ac710_pair_runtime_state_t state;
    slashvibe_ac710_pair_failure_t failure;
    bool active;
    bool rx_confirmed;
    bool tx_confirmed;
    uint8_t bridge_error;
    uint32_t queue_drops;
    uint32_t elapsed_ms;
    uint32_t requested_hall_range_mv; /* Requested V6 range in mV. Always zero on V7. */
    esp_err_t result;
} slashvibe_ac710_pair_runtime_status_t;

/* Creates an idle worker only; does not enumerate USB or initiate pairing. */
esp_err_t slashvibe_ac710_pair_runtime_init(void);
/* Explicit request; one transaction, at most 30 s including USB enumeration. */
esp_err_t slashvibe_ac710_pair_runtime_start(void);
/* Shares the asynchronous start path. V6 accepts 1..3290 mV and defaults to 15 mV.
 * V7 rejects nonzero values before enqueueing. COMPLETE confirms pairing on both peers. */
esp_err_t slashvibe_ac710_pair_runtime_start_with_hall_range(uint32_t hall_range_mv);
void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *status);

#ifdef __cplusplus
}
#endif
