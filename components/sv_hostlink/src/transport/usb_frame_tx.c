#include "hostlink/usb_frame_tx.h"
#include "bsp/usb_device.h"
#include "esp_attr.h"


/* Exclusive access from tx_begin to tx_end, including the encoding step. */
static EXT_RAM_BSS_ATTR uint8_t encoded[SV_USB_ENCODED_MAX];

esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
                             uint32_t generation, uint32_t timeout_ms, uint32_t (*current_generation)(void))
{
    if(!current_generation) return ESP_ERR_INVALID_ARG;
    if(size > SV_USB_PAYLOAD_MAX) return ESP_ERR_INVALID_SIZE;
    esp_err_t result = bsp_usb_cdc_tx_begin(timeout_ms);
    if(!timeout_ms && result == ESP_ERR_TIMEOUT) return ESP_ERR_NOT_FINISHED;
    if(result != ESP_OK) return result;

    size_t length = sv_usb_hdlc_encode(address, body, size, encoded, sizeof(encoded));
    if(!length) result = ESP_ERR_INVALID_ARG;
    else if(generation != current_generation()) result = ESP_ERR_INVALID_STATE;
    else if(timeout_ms == 0) result = bsp_usb_cdc_tx_try_frame(encoded, length);
    else result = bsp_usb_cdc_tx_write_bound(encoded, length, timeout_ms, generation,
                                              current_generation);
    bsp_usb_cdc_tx_end();
    return result;
}
