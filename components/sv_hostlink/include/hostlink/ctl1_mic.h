#pragma once

#include "sv_ctl1_stream.h"
#include "sv_mic/sv_mic_power.h"

#define SV_CTL1_TX_BATTERY_EVENT "status.battery.changed"

const char *sv_ctl1_rx_uart(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_i2s(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_pcm(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_tx_battery(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_tx_hall(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);

/* Last successfully sent facts, scoped to this CDC binding. Age alone is not a change. */
typedef struct {
    bool attempted, sent;
    uint32_t last_poll_ms;
    sv_mic_tx_battery_t last;
} sv_ctl1_power_events_t;
void sv_ctl1_poll_tx_power(sv_ctl1_power_events_t *events, sv_ctl1_stream_t *stream);
