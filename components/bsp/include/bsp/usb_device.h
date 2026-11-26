#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool tinyusb_installed;
    bool mounted;
    bool cdc_connected;
    bool suspended;
} bsp_usb_device_status_t;

typedef void (*bsp_usb_device_status_cb_t)(bsp_usb_device_status_t *status, void *user_ctx);

/* The USB layer initialization is performed once, and the callback and context remain valid; the same configuration can be called repeatedly.
 * The status callback is read-only and bounded. The send interface is not reentrant.
 * A global CDC write lock is held by this driver. The upper-level end releases only the current transmission, without closing the shared port. */
esp_err_t bsp_usb_device_tx_init(bsp_usb_device_status_cb_t status_cb, void *context);
void bsp_usb_device_get_status(bsp_usb_device_status_t *status);
typedef enum {
    BSP_USB_DEVICE_ATTACHED,
    BSP_USB_DEVICE_DETACHED,
    BSP_USB_DEVICE_SUSPENDED,
    BSP_USB_DEVICE_RESUMED,
} bsp_usb_device_event_t;
typedef void (*bsp_usb_device_event_cb_t)(bsp_usb_device_event_t event, void *context);

/* Official device process: allocate shared sending resources, register the RX owner, and then start the device installation.
 * Serial calls are initiated at the startup layer; the event entry remains valid after the first binding, and can be retried with the same binding in case of failure.
 * The driver announces the physical state first, and then notifies the other party. The callback is executed in the TinyUSB task, and the initialization is bounded and non-reentrant.
 * The port follows the lifecycle from system startup to restart. At the upper level, only the sending session is released, and the shared port is not uninstalled. */
/* Bind once before normal USB enumeration. SDK owns callback bytes until return. */
void bsp_usb_vendor_bind(void (*receive)(const uint8_t *, size_t));

esp_err_t bsp_usb_device_prepare(void);
/* When the RX owner is provided and reset, the device event subscription can be omitted with (NULL, NULL). */
esp_err_t bsp_usb_device_start(bsp_usb_device_event_cb_t callback, void *context);
/* Return the USB serial number of this launch. It is an empty string before initialization. */
const char *bsp_usb_device_serial(void);

/* begin/write_bound/try_frame/end represent a session for the same task, with a limited timeout; UINT32_MAX is rejected.
 * The `write` function waits for the FIFO to empty, and clears any unsent data upon disconnection or timeout. The `try_frame` function returns `NOT_FINISHED` when the buffer is full. */
esp_err_t bsp_usb_cdc_tx_begin(uint32_t timeout_ms);
/* Write in segments within the same sending session: Each time it enters the FIFO and waits to be emptied, the connection level is checked.
 * The caller still holds the write lock for begin/end; if the replacement fails, no further writing will occur, and the already queued fragments will be cleared. */
esp_err_t bsp_usb_cdc_tx_write_bound(const void *data, size_t len, uint32_t timeout_ms,
                                   uint32_t generation, uint32_t (*read_generation)(void));
/* Under the TX lock, enqueue one complete frame without waiting. Retry only
 * ESP_ERR_NOT_FINISHED, which means no bytes were written. */
esp_err_t bsp_usb_cdc_tx_try_frame(const void *data, size_t len);
void bsp_usb_cdc_tx_end(void);
typedef struct {
    /* TinyUSB task call. Only provides bounded notifications/claims, does not manipulate the UI, and does not register a second reader. */
    void (*received)(uint8_t interface_number);
    void (*line_state)(uint8_t interface_number, bool dtr, bool rts);
    /* DTR falling edge, unplugging or continuous re-mounting. Synchronized by the USB task, failed at the current receiving level. */
    void (*reset)(void);
} bsp_usb_cdc_rx_callbacks_t;

/* USB Serial registration of the unique recipient before installation; duplicate entry allowed, the same entry can be registered repeatedly, error returned for re-binding. */
esp_err_t bsp_usb_cdc_rx_bind(const bsp_usb_cdc_rx_callbacks_t *callbacks);
/* Only the owner of the registered recipient can read CDC0; the buffer is held by the caller, and the actual number of bytes returned is preserved. */
uint32_t bsp_usb_cdc_rx_available(void);
/* The contents of the received callback can be directly read. Independent workers should use the following level of checking. */
uint32_t bsp_usb_cdc_rx_read(void *buffer, uint32_t capacity);
/* accept only checks whether the current batch is valid, without blocking or re-entering USB. Returns 0 if the FIFO read lock is not obtained or the request is denied. */
uint32_t bsp_usb_cdc_rx_read_if(void *buffer, uint32_t capacity,
                                bool (*accept)(void *), void *context);

#ifdef __cplusplus
}
#endif
