#include "recovery_ctl1.h"
#include "recovery_usb.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "sv_ctl1_stream.h"
#include "hostlink/usb_frame_tx.h"

static sv_ctl1_stream_t stream;
static const sv_ctl1_method_t methods[] = {
    {"ESP32P4", "diag.firmware.read", sv_ctl1_firmware, 0},
    {"ESP32P4", "maint.ota.inspect", sv_ctl1_ota_inspect, 0},
    {"ESP32P4", "sys.protocol.hello", sv_ctl1_hello, 0},
    {"ESP32P4", "sys.protocol.list", sv_ctl1_list, 0},
};

static uint32_t recovery_ctl1_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static sv_ctl1_tx_result_t try_frame(const char *data, size_t len, uint32_t generation)
{
    esp_err_t result = sv_usb_frame_write_bound(SV_USB_CONTROL_MESSAGE, data, len, generation, 0,
                                                 slashvibe_recovery_usb_generation);
    if(result == ESP_OK) return SV_CTL1_TX_SENT;
    if(result == ESP_ERR_NOT_FINISHED) return SV_CTL1_TX_BUSY;
    return result == ESP_FAIL ? SV_CTL1_TX_PARTIAL : SV_CTL1_TX_FAILED;
}

static bool read_recovery_evidence(bool *recovered, const char **last_invalid)
{
    const esp_partition_t *invalid = esp_ota_get_last_invalid_partition();
    *recovered = invalid != NULL;
    *last_invalid = invalid ? invalid->label : "-";
    return true;
}

void recovery_ctl1_reset(void)
{
    static const sv_ctl1_transport_t transport = {
        .generation = slashvibe_recovery_usb_generation, .now_ms = recovery_ctl1_now_ms,
        .try_frame = try_frame,
    };
    const esp_app_desc_t *app = esp_app_get_description();
    const sv_ctl1_device_t device = {
        .mode = "recovery", .board = CONFIG_SLASHVIBE_RECOVERY_BOARD_PROFILE_NAME,
        .application = app->project_name, .read_recovery_evidence = read_recovery_evidence,
        .firmware = app->version, .idf = app->idf_ver, .elf_sha256 = app->app_elf_sha256,
        .methods = methods, .method_count = sizeof(methods)/sizeof(methods[0]),
    };
    sv_ctl1_stream_reset(&stream, &device, &transport);
}

void recovery_ctl1_receive(const uint8_t *data, size_t size)
{
    sv_ctl1_stream_receive(&stream, data, size, recovery_ctl1_now_ms());
}

void recovery_ctl1_poll(void)
{
    (void)sv_ctl1_stream_poll(&stream);
}
