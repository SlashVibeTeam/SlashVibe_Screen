#pragma once

#include "hostlink/ctl1_mic.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#define SV_CTL1_V7_TX (CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL && \
                       CONFIG_SLASHVIBE_MIC_AC710_COMPAT)

/* Allow up to 750 ms each for cursor synchronization and the action, with
 * the remaining time reserved for worker scheduling. */
enum { SV_CTL1_TX_BUDGET_MS = 1700 };
#define SV_CTL1_IMU_EVENT "imu.sample.changed"

bool sv_ctl1_tx_is_query(sv_ctl1_method_fn handle);

typedef const char *sv_ctl1_tx_handler_t(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
sv_ctl1_tx_handler_t sv_ctl1_imu_diag, sv_ctl1_tx_sample;
sv_ctl1_tx_handler_t sv_ctl1_tx_cursor, sv_ctl1_tx_ping;
sv_ctl1_tx_handler_t sv_ctl1_tx_battery_refresh, sv_ctl1_tx_voltage;
sv_ctl1_tx_handler_t sv_ctl1_tx_play, sv_ctl1_tx_play_custom, sv_ctl1_tx_stop;
sv_ctl1_tx_handler_t sv_ctl1_tx_haptic, sv_ctl1_tx_haptic_enabled, sv_ctl1_tx_haptic_set;
sv_ctl1_tx_handler_t sv_ctl1_tx_calibration, sv_ctl1_tx_calibrate;
sv_ctl1_tx_handler_t sv_ctl1_tx_recalibrate, sv_ctl1_tx_cancel;
sv_ctl1_tx_handler_t sv_ctl1_tx_stream, sv_ctl1_tx_open, sv_ctl1_tx_close;
sv_ctl1_tx_handler_t sv_ctl1_tx_inactivity, sv_ctl1_tx_inactivity_set;
sv_ctl1_tx_handler_t sv_ctl1_tx_led, sv_ctl1_tx_led_set;

typedef struct {
    /* received tracks the last successful write; processed also includes
     * terminal drops so a later poll cannot resurrect them. */
    uint32_t received, epoch, source, series, processed;
    uint32_t retry_ms, last_sent_ms;
    uint32_t recovered, skipped, expired, exhausted, failed;
    uint32_t published, coalesced, usb_busy, worker_deferred, max_interval_ms;
    uint8_t retries;
    bool backing_off;
    bool bound;
    bool sent;
} sv_ctl1_imu_events_t;

/* CDC reader only. Skip earlier samples after a successful OPEN reply.
 * Repeated acknowledgments preserve the cursor. */
void sv_ctl1_imu_opened(sv_ctl1_imu_events_t *events, uint32_t generation);
/* Each poll attempts at most one nonblocking write of a valid sample. */
void sv_ctl1_poll_imu(sv_ctl1_imu_events_t *events, sv_ctl1_stream_t *stream);
