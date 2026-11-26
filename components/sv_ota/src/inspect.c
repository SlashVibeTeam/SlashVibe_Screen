#include "sv_ota_inspect.h"
#include "esp_ota_ops.h"

esp_err_t sv_ota_inspect(sv_ota_inspection_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *configured = esp_ota_get_boot_partition();
    if(!running || !configured) return ESP_ERR_INVALID_STATE;
    const char *health = "factory";
    bool pending = false;
    if(running->subtype != ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        esp_ota_img_states_t state;
        esp_err_t result = esp_ota_get_state_partition(running, &state);
        if(result != ESP_OK) return result;
        switch(state) {
        case ESP_OTA_IMG_NEW: health = "new"; break;
        case ESP_OTA_IMG_PENDING_VERIFY: health = "pending_verify"; pending = true; break;
        case ESP_OTA_IMG_VALID: health = "valid"; break;
        case ESP_OTA_IMG_INVALID: health = "invalid"; break;
        case ESP_OTA_IMG_ABORTED: health = "aborted"; break;
        case ESP_OTA_IMG_UNDEFINED: health = "undefined"; break;
        default: health = "unknown"; break;
        }
    }
    *out = (sv_ota_inspection_t){.running = running->label, .configured = configured->label,
                                  .health = health, .pending_verify = pending};
    return ESP_OK;
}
