#include "bsp/usb_device.h"
#include "bsp/board_usb_serial_jtag.h"
#include "bsp/usb_descriptors.h"
#include "usb_device_internal.h"

#include <stdatomic.h>
#include "esp_mac.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tusb.h"
#include "class/cdc/cdc_device.h"

#define USB_DEVICE_TASK_STACK_SIZE 4096
#define USB_DEVICE_TASK_PRIORITY 9
#define USB_DEVICE_TASK_CORE_ID 0

enum {
    DEVICE_INSTALLED = 1U,
    DEVICE_MOUNTED = 2U,
};
static atomic_uint s_state;
static _Atomic(const char *) s_serial;
static bool s_callback_bound;
static bsp_usb_device_event_cb_t s_callback;
static void *s_context;

static void physical_status(bsp_usb_device_status_t *out, void *context)
{
    (void)context;
    const unsigned state = atomic_load(&s_state);
    out->tinyusb_installed = (state & DEVICE_INSTALLED) != 0;
    out->mounted = out->tinyusb_installed && (state & DEVICE_MOUNTED) != 0 && tud_mounted();
    /* Hibernate directly reads the SDK cache, and targets that do not have notification callbacks can still report the actual status. */
    out->suspended = out->mounted && tud_suspended();
    out->cdc_connected = out->mounted && !out->suspended && tud_cdc_n_connected(0);
}

static void device_event(tinyusb_event_t *event, void *context)
{
    (void)context;
    bsp_usb_device_event_t translated;
    switch(event->id) {
    case TINYUSB_EVENT_ATTACHED: {
        unsigned previous = atomic_fetch_or(&s_state, DEVICE_MOUNTED);
        bsp_usb_cdc_rx_mounted((previous & DEVICE_MOUNTED) != 0);
        translated = BSP_USB_DEVICE_ATTACHED;
        break;
    }
    case TINYUSB_EVENT_DETACHED:
        atomic_fetch_and(&s_state, ~(unsigned)DEVICE_MOUNTED);
        bsp_usb_cdc_rx_detached();
        translated = BSP_USB_DEVICE_DETACHED;
        break;
#ifdef CONFIG_TINYUSB_SUSPEND_CALLBACK
    case TINYUSB_EVENT_SUSPENDED:
        translated = BSP_USB_DEVICE_SUSPENDED;
        break;
#endif
#ifdef CONFIG_TINYUSB_RESUME_CALLBACK
    case TINYUSB_EVENT_RESUMED:
        translated = BSP_USB_DEVICE_RESUMED;
        break;
#endif
    default:
        return;
    }
    if(s_callback) s_callback(translated, s_context);
}

esp_err_t bsp_usb_device_prepare(void)
{
    return bsp_usb_device_tx_init(physical_status, NULL);
}

const char *bsp_usb_device_serial(void)
{
    const char *serial = atomic_load(&s_serial);
    return serial ? serial : "";
}

static esp_err_t prepare_serial(void)
{
    static char generated_serial[13];
    static const char hex[] = "0123456789ABCDEF";
    if(atomic_load(&s_serial)) return ESP_OK;

    const char **descriptor_serial = &usb_string_descriptor[BSP_USB_SERIAL_STRING_INDEX];
    if((*descriptor_serial)[0] == '\0') {
        uint8_t mac[6];
        esp_err_t result = esp_efuse_mac_get_default(mac);
        if(result != ESP_OK) return result;
        for(size_t i = 0; i < sizeof(mac); ++i) {
            generated_serial[2 * i] = hex[mac[i] >> 4];
            generated_serial[2 * i + 1] = hex[mac[i] & 0x0F];
        }
        *descriptor_serial = generated_serial;
    }
    atomic_store(&s_serial, *descriptor_serial);
    return ESP_OK;
}

esp_err_t bsp_usb_device_start(bsp_usb_device_event_cb_t callback, void *context)
{
    if(callback == NULL && (context != NULL || !bsp_usb_cdc_rx_handles_reset())) return ESP_ERR_INVALID_ARG;
    if(!bsp_usb_cdc_rx_bound()) return ESP_ERR_INVALID_STATE;
    if(s_callback_bound && (s_callback != callback || s_context != context)) return ESP_ERR_INVALID_STATE;
    if(atomic_load(&s_state) & DEVICE_INSTALLED) return ESP_OK;

    esp_err_t result = bsp_usb_device_prepare();
    if(result != ESP_OK) return result;
    result = prepare_serial();
    if(result != ESP_OK) return result;
    s_callback_bound = true;
    s_callback = callback;
    s_context = context;
    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG(device_event);
    config.task = TINYUSB_TASK_CUSTOM(USB_DEVICE_TASK_STACK_SIZE,
                                     USB_DEVICE_TASK_PRIORITY,
                                     USB_DEVICE_TASK_CORE_ID);
    config.descriptor.device = &usb_desc_device;
    config.descriptor.full_speed_config = usb_fs_configuration_descriptor;
    config.descriptor.string = usb_string_descriptor;
    config.descriptor.string_count = usb_string_descriptor_count;
#if TUD_OPT_HIGH_SPEED
    config.descriptor.high_speed_config = usb_hs_configuration_descriptor;
    config.descriptor.qualifier = &usb_device_qualifier;
#endif
    result = tinyusb_driver_install(&config);
    /* During the installation process, you may have received a mount event; retain it if it is successful, and do not publish it if it fails. */
    if(result == ESP_OK) atomic_fetch_or(&s_state, DEVICE_INSTALLED);
    else atomic_store(&s_state, 0);
    return result;
}

#if CFG_TUD_VENDOR
static void (*s_vendor_receive)(const uint8_t *, size_t);

void bsp_usb_vendor_bind(void (*receive)(const uint8_t *, size_t))
{
    s_vendor_receive = receive;
}

#if CFG_TUD_API_V0_19_COMPAT
void tud_vendor_rx_cb(uint8_t index, const uint8_t *data, uint16_t size)
#else
void tud_vendor_rx_cb(uint8_t index, const uint8_t *data, uint32_t size)
#endif
{
    if(index == 0 && s_vendor_receive) s_vendor_receive(data, size);
}
#endif
