#pragma once

#include "sv_ctl1_session.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* Register RX radio AUX and wired POGO control independently. */
#define SV_CTL1_TX_CONTROL_ENABLED CONFIG_SLASHVIBE_MIC_TX_AUX

#define SV_CTL1_TX_USB_ENABLED \
    (CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE && CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT && \
     CONFIG_SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED)

/* Allow up to 750 ms each for cursor synchronization and the action, with
 * the remaining time reserved for worker scheduling. */
enum { SV_CTL1_TX_BUDGET_MS = 1700 };

bool sv_ctl1_tx_is_query(sv_ctl1_method_fn handle);
bool sv_ctl1_tx_allows_imu_events(sv_ctl1_method_fn handle);

typedef const char *sv_ctl1_tx_handler_t(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
/* The CDC reader sets the total budget before queueing, using the method default if omitted. */
bool sv_ctl1_tx_usb_timeout(sv_ctl1_value_t args, uint32_t *timeout_ms);
sv_ctl1_tx_handler_t sv_ctl1_tx_usb_capabilities;
sv_ctl1_tx_handler_t sv_ctl1_tx_usb_exchange;
sv_ctl1_tx_handler_t sv_ctl1_tx_cursor_read;
sv_ctl1_tx_handler_t sv_ctl1_tx_ping;
sv_ctl1_tx_handler_t sv_ctl1_tx_battery_refresh;
sv_ctl1_tx_handler_t sv_ctl1_tx_voltage_read;
sv_ctl1_tx_handler_t sv_ctl1_haptic_play;
sv_ctl1_tx_handler_t sv_ctl1_haptic_play_custom;
sv_ctl1_tx_handler_t sv_ctl1_haptic_stop;
sv_ctl1_tx_handler_t sv_ctl1_haptic_state_read;
sv_ctl1_tx_handler_t sv_ctl1_haptic_enabled_read;
sv_ctl1_tx_handler_t sv_ctl1_haptic_enabled_set;
sv_ctl1_tx_handler_t sv_ctl1_imu_calibration_read;
sv_ctl1_tx_handler_t sv_ctl1_imu_calibration_start;
sv_ctl1_tx_handler_t sv_ctl1_imu_calibration_restart;
sv_ctl1_tx_handler_t sv_ctl1_imu_calibration_cancel;
sv_ctl1_tx_handler_t sv_ctl1_imu_stream_read;
sv_ctl1_tx_handler_t sv_ctl1_imu_stream_open;
sv_ctl1_tx_handler_t sv_ctl1_imu_stream_close;
sv_ctl1_tx_handler_t sv_ctl1_tx_inactivity_read;
sv_ctl1_tx_handler_t sv_ctl1_tx_inactivity_set;
sv_ctl1_tx_handler_t sv_ctl1_tx_led_read;
sv_ctl1_tx_handler_t sv_ctl1_tx_led_set;
