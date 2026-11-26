#include "bsp/usb_device.h"
#include "usb_device_internal.h"
#include "class/cdc/cdc_device.h"
#include <stdatomic.h>

/* The locked TinyUSB CDC class performs the accept operation within its FIFO read lock, and then moves the read pointer. */
uint32_t sv_tud_cdc_read_if(uint8_t itf, void *buffer, uint32_t capacity,
                            bool (*accept)(void *), void *context);

typedef enum {
    RX_DTR_UNSEEN,   /* Preserve the receiving actions before the first DTR notification. */
    RX_DTR_OPEN,
    RX_CLOSED,
} rx_state_t;

static bsp_usb_cdc_rx_callbacks_t s_callbacks;
static _Atomic(rx_state_t) s_rx_state = RX_DTR_UNSEEN;

esp_err_t bsp_usb_cdc_rx_bind(const bsp_usb_cdc_rx_callbacks_t *callbacks)
{
    if(callbacks == NULL || callbacks->received == NULL ||
       (callbacks->reset == NULL && callbacks->line_state == NULL)) return ESP_ERR_INVALID_ARG;
    if(s_callbacks.received != NULL) {
        return s_callbacks.received == callbacks->received &&
               s_callbacks.line_state == callbacks->line_state &&
               s_callbacks.reset == callbacks->reset ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_callbacks = *callbacks;
    return ESP_OK;
}

bool bsp_usb_cdc_rx_bound(void) { return s_callbacks.received != NULL; }
bool bsp_usb_cdc_rx_handles_reset(void) { return s_callbacks.reset != NULL; }

static void close_rx(void)
{
    atomic_store(&s_rx_state, RX_CLOSED);
    if(s_callbacks.reset) s_callbacks.reset();
}

void bsp_usb_cdc_rx_mounted(bool remounted)
{
    /* The CDC class has cleared the FIFO at the endpoint reconfiguration; a bus reset may not require a separate DETACHED. */
    if(remounted) close_rx();
    atomic_store(&s_rx_state, RX_DTR_UNSEEN);
}

void bsp_usb_cdc_rx_detached(void)
{
    close_rx();
}

uint32_t bsp_usb_cdc_rx_available(void)
{
    return atomic_load(&s_rx_state) == RX_CLOSED ? 0 : tud_cdc_n_available(0);
}

uint32_t bsp_usb_cdc_rx_read(void *buffer, uint32_t capacity)
{
    if(buffer == NULL || capacity == 0 || atomic_load(&s_rx_state) == RX_CLOSED) return 0;
    return tud_cdc_n_read(0, buffer, capacity);
}

typedef struct {
    bool (*accept)(void *);
    void *context;
} rx_guard_t;

static bool may_read(void *opaque)
{
    const rx_guard_t *guard = opaque;
    return atomic_load(&s_rx_state) != RX_CLOSED && guard->accept(guard->context);
}

uint32_t bsp_usb_cdc_rx_read_if(void *buffer, uint32_t capacity,
                                bool (*accept)(void *), void *context)
{
    if(buffer == NULL || capacity == 0 || accept == NULL) return 0;
    rx_guard_t guard = {.accept = accept, .context = context};
    return sv_tud_cdc_read_if(0, buffer, capacity, may_read, &guard);
}

void tud_cdc_rx_cb(uint8_t itf)
{
    if(itf != 0) return;
    if(atomic_load(&s_rx_state) == RX_CLOSED) {
        tud_cdc_n_read_flush(itf);
    } else if(s_callbacks.received) {
        s_callbacks.received(itf);
    }
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
    if(itf != 0) return;
    rx_state_t previous = atomic_load(&s_rx_state);
    if(!dtr && previous == RX_DTR_OPEN) {
        close_rx();
        tud_cdc_n_read_flush(itf);
    } else if(dtr && previous != RX_DTR_OPEN) {
        /* Clean up the data that enters the FIFO during explicit shutdown. The first packet that arrives after the notification is enabled is reserved for new connections. */
        if(previous == RX_CLOSED) tud_cdc_n_read_flush(itf);
        atomic_store(&s_rx_state, RX_DTR_OPEN);
    }
    if(s_callbacks.line_state) s_callbacks.line_state(itf, dtr, rts);
}
