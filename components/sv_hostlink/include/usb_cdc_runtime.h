#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*usb_cdc_runtime_rx_cb_t)(const uint8_t *data, size_t len, void *user_ctx);
typedef void (*usb_cdc_runtime_poll_cb_t)(void *user_ctx);

/* Connection settings for the worker. Required for all fields except "poll"; executed in the RX task, and the protocol is not processed in the USB callback.
 * The received data is only valid during the callback period. The time-consuming tasks are copied to the bounded queue by the processor. */
typedef struct {
    usb_cdc_runtime_rx_cb_t receive;
    usb_cdc_runtime_poll_cb_t poll;
    void (*disconnect)(void);
    void (*set_suspended)(bool suspended);
    void (*hostlink_timeout)(void);
    bool (*try_enable_hostlink)(void);
} usb_cdc_runtime_ops_t;

/* USB Serial start before installation, entry copied by value, user_ctx valid during operation; creation can be retried if failed.
 * The same entry should not be launched repeatedly due to idempicity; once it has started, the entry should not be changed. It is necessary to avoid changing the recipient during the half-frame period. */
esp_err_t usb_cdc_runtime_start(const usb_cdc_runtime_ops_t *ops, void *user_ctx);
/* Only from the CDC task. Shorten the next idle wait, never to zero ticks. */
void usb_cdc_runtime_limit_poll_wait(uint32_t delay_ms);
void usb_cdc_runtime_notify_disconnect(void);
uint32_t usb_cdc_runtime_connection_generation(void);
/* The synchronous receive chain of the CDC reader uses the binding flag at the level when these bytes are read in.
 * The `writer` variable continues to use `usb_cdc_runtime_connection_generation` during real-time connections. */
uint32_t usb_cdc_runtime_request_generation(void);
void usb_cdc_runtime_notify_suspended(bool suspended);
void usb_cdc_runtime_notify_hostlink_timeout(void);
esp_err_t usb_cdc_runtime_request_hostlink_enable(void);

#ifdef __cplusplus
}
#endif
