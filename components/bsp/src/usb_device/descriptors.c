#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "sdkconfig.h"
#include "tusb.h"
#include "class/cdc/cdc_device.h"
#if CFG_TUD_AUDIO
#include "uac_descriptors.h"
#endif
#include "bsp/usb_descriptors.h"

#define USB_VID CONFIG_SLASHVIBE_USB_VID
#define USB_PID CONFIG_SLASHVIBE_USB_PID
#define USB_BCD 0x0100

#if CFG_TUD_VENDOR
#define USB_STREAMING_DESC_LEN 16
#define USB_STREAMING_DESCRIPTOR(packet_size) \
    9, TUSB_DESC_INTERFACE, ITF_NUM_STREAMING, 0, 1, TUSB_CLASS_VENDOR_SPECIFIC, 0, 0, 0, \
    7, TUSB_DESC_ENDPOINT, EPNUM_STREAMING_OUT, TUSB_XFER_BULK, U16_TO_U8S_LE(packet_size), 0
#else
#define USB_STREAMING_DESC_LEN 0
#endif

#if CFG_TUD_AUDIO
#define USB_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_AUDIO_DEVICE_DESC_LEN + TUD_CDC_DESC_LEN + USB_STREAMING_DESC_LEN)
#define USB_AUDIO_CONTROL_STRING_INDEX 5
/* At high speed, bInterval=4 is 1 ms. Up to 49 mono samples fit in the 98-byte V7 buffer. */
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
#define BSP_UAC_HS_OUT_INTERVAL 4
#else
#define BSP_UAC_HS_OUT_INTERVAL 1
#endif
#else
#define USB_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + USB_STREAMING_DESC_LEN)
#endif
#define USB_CDC_STRING_INDEX 4

const tusb_desc_device_t usb_desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = USB_BCD,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = BSP_USB_SERIAL_STRING_INDEX,
    .bNumConfigurations = 0x01,
};

const uint8_t usb_fs_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, USB_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, USB_CDC_STRING_INDEX, EPNUM_CDC_NOTIF, 8,
                       EPNUM_CDC_OUT, EPNUM_CDC_IN, 64),
#if CFG_TUD_AUDIO
#if SPEAK_CHANNEL_NUM
    TUD_AUDIO_MIC_SPEAK_DESCRIPTOR_INTERVAL(ITF_NUM_AUDIO_CONTROL, USB_AUDIO_CONTROL_STRING_INDEX,
                                            EPNUM_AUDIO_OUT, EPNUM_AUDIO_IN, EPNUM_AUDIO_FEEDBACK,
                                            1, 1, 1, 3),
#else
    TUD_AUDIO_MIC_DESCRIPTOR_INTERVAL(ITF_NUM_AUDIO_CONTROL, USB_AUDIO_CONTROL_STRING_INDEX,
                                      EPNUM_AUDIO_IN, 1),
#endif
#endif
#if CFG_TUD_VENDOR
    USB_STREAMING_DESCRIPTOR(64),
#endif
};

#if (TUD_OPT_HIGH_SPEED)
const tusb_desc_device_qualifier_t usb_device_qualifier = {
    .bLength = sizeof(tusb_desc_device_qualifier_t),
    .bDescriptorType = TUSB_DESC_DEVICE_QUALIFIER,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .bNumConfigurations = 0x01,
    .bReserved = 0,
};

const uint8_t usb_hs_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, USB_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, USB_CDC_STRING_INDEX, EPNUM_CDC_NOTIF, 8,
                       EPNUM_CDC_OUT, EPNUM_CDC_IN, 512),
#if CFG_TUD_AUDIO
#if SPEAK_CHANNEL_NUM
    TUD_AUDIO_MIC_SPEAK_DESCRIPTOR_INTERVAL(ITF_NUM_AUDIO_CONTROL, USB_AUDIO_CONTROL_STRING_INDEX,
                                            EPNUM_AUDIO_OUT, EPNUM_AUDIO_IN, EPNUM_AUDIO_FEEDBACK,
                                            4, BSP_UAC_HS_OUT_INTERVAL, 4, 4),
#else
    TUD_AUDIO_MIC_DESCRIPTOR_INTERVAL(ITF_NUM_AUDIO_CONTROL, USB_AUDIO_CONTROL_STRING_INDEX,
                                      EPNUM_AUDIO_IN, 4),
#endif
#endif
#if CFG_TUD_VENDOR
    USB_STREAMING_DESCRIPTOR(512),
#endif
};
#endif

const char *usb_string_descriptor[] = {
    (const char[]){0x09, 0x04},
    CONFIG_SLASHVIBE_USB_MANUFACTURER_STRING,
    CONFIG_SLASHVIBE_USB_PRODUCT_STRING,
    [BSP_USB_SERIAL_STRING_INDEX] = CONFIG_SLASHVIBE_USB_SERIAL_STRING,
    CONFIG_SLASHVIBE_USB_CDC_STRING,
#if CFG_TUD_AUDIO
    CONFIG_SLASHVIBE_USB_AUDIO_CONTROL_STRING,
#if SPEAK_CHANNEL_NUM
    CONFIG_SLASHVIBE_USB_SPEAKER_STRING,
#endif
    CONFIG_SLASHVIBE_USB_MIC_STRING,
#endif
};

const size_t usb_string_descriptor_count =
    sizeof(usb_string_descriptor) / sizeof(usb_string_descriptor[0]);
