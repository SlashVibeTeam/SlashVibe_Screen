#pragma once

#include "sv_ctl1_stream.h"

#define SV_CTL1_IMU_EVENT "imu.sample.changed"

const char *sv_ctl1_imu_diag(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_imu_sample_read(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);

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
