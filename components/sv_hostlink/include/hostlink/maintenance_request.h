#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define USB_OTA_BIN_PROTOCOL_VERSION 1U
#define USB_OTA_BIN_PROTOCOL_PAYLOAD_MAX 512U

typedef enum {
    USB_OTA_BIN_TYPE_WORKFLOW_UI = 0x70,
    USB_OTA_BIN_TYPE_HELLO = 0x01,
    USB_OTA_BIN_TYPE_OTA_BEGIN = 0x10,
    USB_OTA_BIN_TYPE_OTA_DATA = 0x11,
    USB_OTA_BIN_TYPE_OTA_END = 0x12,
    USB_OTA_BIN_TYPE_OTA_ABORT = 0x13,
    USB_OTA_BIN_TYPE_OTA_STATUS = 0x14,
    USB_OTA_BIN_TYPE_TX_OTA_BEGIN = 0x20,
    USB_OTA_BIN_TYPE_TX_OTA_DATA = 0x21,
    USB_OTA_BIN_TYPE_TX_OTA_END = 0x22,
    USB_OTA_BIN_TYPE_TX_OTA_ABORT = 0x23,
    USB_OTA_BIN_TYPE_TX_OTA_QUERY = 0x24,
    /* Address 5: RX firmware maintenance. */
    USB_OTA_BIN_TYPE_RX_OTA_BEGIN = 0x50,
    USB_OTA_BIN_TYPE_RX_OTA_DATA = 0x51,
    USB_OTA_BIN_TYPE_RX_OTA_END = 0x52,
    USB_OTA_BIN_TYPE_RX_OTA_ABORT = 0x53,
    USB_OTA_BIN_TYPE_RX_OTA_QUERY = 0x54,
    USB_OTA_BIN_TYPE_IMAGE_BEGIN = 0x40,
    USB_OTA_BIN_TYPE_IMAGE_DATA = 0x41,
    USB_OTA_BIN_TYPE_IMAGE_SHOW = 0x42,
    USB_OTA_BIN_TYPE_IMAGE_CLEAR = 0x43,
    USB_OTA_BIN_TYPE_IMAGE_ABORT = 0x44,
    USB_OTA_BIN_TYPE_IMAGE_STATUS = 0x45,
    /* UI assets in an application installation. */
    USB_OTA_BIN_TYPE_UI_ASSETS_BEGIN = 0x60,
    USB_OTA_BIN_TYPE_UI_ASSETS_DATA = 0x61,
    USB_OTA_BIN_TYPE_UI_ASSETS_END = 0x62,
    USB_OTA_BIN_TYPE_UI_ASSETS_ABORT = 0x63,
    USB_OTA_BIN_TYPE_UI_ASSETS_STATUS = 0x64,
} usb_ota_bin_type_t;

typedef struct {
    uint8_t type;
    uint16_t seq;
    uint32_t arg0;
    const uint8_t *payload;
    uint16_t payload_len;
} usb_ota_bin_frame_t;

#ifdef __cplusplus
}
#endif
