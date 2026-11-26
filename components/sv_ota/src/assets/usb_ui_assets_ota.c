#include "usb_ui_assets_ota.h"

#include <stdio.h>
#include <string.h>
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include "slashvibe_ui_asset_boot.h"
#include "slashvibe_ui_asset_metadata.h"
#include "slashvibe_ui_asset_writer.h"
#include "session_platform.h"
#include "usb_ota_session_runtime.h"

/* The persistent context does not occupy the call stack of the USB worker. All mutations are executed serially by this worker. */
static sv_ui_asset_writer_t s_writer;
static sv_ui_asset_metadata_record_t s_record;
static bool s_present;
static bool s_committed;
static esp_err_t s_abort_result;

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool ascii_token(const uint8_t *text, size_t length)
{
    size_t end = 0;
    while(end < length && text[end] >= 0x21U && text[end] <= 0x7eU) ++end;
    if(end == 0U || end == length) return false;
    for(size_t i = end; i < length; ++i) if(text[i] != 0U) return false;
    return true;
}

static const esp_partition_t *target_app(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
        s_record.slot == 0U ? ESP_PARTITION_SUBTYPE_APP_OTA_0 : ESP_PARTITION_SUBTYPE_APP_OTA_1,
        s_record.slot == 0U ? "ota_0" : "ota_1");
}

static uint8_t partition_slot(const esp_partition_t *partition)
{
    if(!partition) return UINT8_MAX;
    switch(partition->subtype) {
        case ESP_PARTITION_SUBTYPE_APP_OTA_0: return 0;
        case ESP_PARTITION_SUBTYPE_APP_OTA_1: return 1;
        case ESP_PARTITION_SUBTYPE_APP_FACTORY: return 2;
        default: return UINT8_MAX;
    }
}

void usb_ui_assets_ota_status(sv_ui_ota_progress_t *progress)
{
    sv_ui_asset_writer_status_t writer = {0};
    (void)sv_ui_asset_writer_get_status(&s_writer, &writer);
    *progress = (sv_ui_ota_progress_t){
        .state = writer.state, .accepted = writer.accepted_size,
        .durable = writer.durable_size, .expected = writer.expected_size,
        .running = partition_slot(esp_ota_get_running_partition()),
        .configured = partition_slot(esp_ota_get_boot_partition()),
        .target = partition_slot(s_present ? target_app() : esp_ota_get_next_update_partition(NULL)),
        .has_bundle = s_record.asset_size != 0,
    };
    if(progress->has_bundle) memcpy(progress->bundle, s_record.bundle_id, sizeof(progress->bundle));
    if(!s_present && s_record.phase == SV_UI_ASSET_PHASE_ABORTED)
        progress->state = s_abort_result == ESP_OK ? SV_UI_ASSET_WRITER_ABORTED : SV_UI_ASSET_WRITER_FAILED;
}

static esp_err_t fail_transfer(esp_err_t error)
{
    sv_ota_session_platform()->write_formatted("SVUIOTA:ERR %s", esp_err_to_name(error));
    usb_ota_session_runtime_abort_with_event();
    return error;
}

esp_err_t usb_ui_assets_ota_begin(size_t size, const uint8_t *payload, size_t length)
{
    if(!sv_ota_session_platform_ready()) return ESP_ERR_INVALID_STATE;
    if(s_present || usb_ota_session_runtime_is_active() || sv_ota_session_platform()->external_update_active())
        return ESP_ERR_INVALID_STATE;
    if(payload == NULL || length != USB_UI_ASSETS_BEGIN_SIZE || size == 0U ||
       size > SV_UI_ASSET_WRITER_CAPACITY) return ESP_ERR_INVALID_SIZE;
    if(memcmp(payload, "SVUB", 4) != 0 || payload[4] != 1U || payload[5] != 0U ||
       payload[6] != 0U || payload[7] != 0U || u32(payload + 8) == 0U ||
       u32(payload + 8) > 0x300000U || u32(payload + 12) != 1U ||
       !ascii_token(payload + 144, 32) || !ascii_token(payload + 176, 16))
        return ESP_ERR_INVALID_ARG;
    sv_ui_asset_capability_t capability;
    sv_ui_asset_boot_get_capability(&capability);
    if(!capability.supported || memcmp(payload + 112, capability.layout_sha256, 32) != 0 ||
       memcmp(payload + 144, capability.profile, 32) != 0) return ESP_ERR_NOT_SUPPORTED;

    sv_ui_asset_writer_init(&s_writer);
    esp_err_t result = sv_ui_asset_writer_begin(&s_writer, size, payload + 80, 32, now_ms());
    if(result != ESP_OK) return result; /* begin performs zero flash I/O. */
    memset(&s_record, 0, sizeof(s_record));
    s_record.phase = SV_UI_ASSET_PHASE_STAGING;
    s_record.slot = strcmp(s_writer.status.target_app, "ota_0") == 0 ? 0U : 1U;
    s_record.asset_size = (uint32_t)size;
    s_record.app_size = u32(payload + 8);
    s_record.schema = 1U;
    memcpy(s_record.app_sha256, payload + 16, 32);
    memcpy(s_record.app_elf_sha256, payload + 48, 32);
    memcpy(s_record.asset_sha256, payload + 80, 32);
    memcpy(s_record.pack_version, payload + 176, 16);
    uint8_t identity[4 + USB_UI_ASSETS_BEGIN_SIZE];
    for(unsigned i = 0; i < 4U; ++i) identity[i] = (uint8_t)(size >> (8U * i));
    memcpy(identity + 4, payload, length);
    if(mbedtls_sha256(identity, sizeof(identity), s_record.bundle_id, 0) != 0) {
        (void)sv_ui_asset_writer_abort(&s_writer);
        memset(&s_record, 0, sizeof(s_record));
        return ESP_FAIL;
    }
    if(!usb_ota_session_runtime_prepare_assets(size, target_app())) {
        (void)sv_ui_asset_writer_abort(&s_writer);
        memset(&s_record, 0, sizeof(s_record));
        return ESP_FAIL;
    }
    s_present = true;
    s_committed = false;
    s_abort_result = ESP_OK;
    result = sv_ui_asset_metadata_store(&s_record);
    return result == ESP_OK ? ESP_OK : fail_transfer(result);
}

esp_err_t usb_ui_assets_ota_write(size_t offset, const uint8_t *data, size_t length)
{
    if(!s_present || s_committed || s_record.phase != SV_UI_ASSET_PHASE_STAGING)
        return ESP_ERR_INVALID_STATE;
    esp_err_t result = sv_ui_asset_writer_write(&s_writer, offset, data, length, now_ms());
    if(result != ESP_OK) return fail_transfer(result);
    if(!usb_ota_session_runtime_assets_progress(s_writer.status.accepted_size, false))
        return fail_transfer(ESP_ERR_INVALID_STATE);
    return ESP_OK;
}

typedef struct { const esp_partition_t *partition; } read_context_t;
static bool pack_read(void *context, size_t offset, void *buffer, size_t size)
{
    const read_context_t *read = context;
    return esp_partition_read(read->partition, offset, buffer, size) == ESP_OK;
}

esp_err_t usb_ui_assets_ota_finish(void)
{
    if(!s_present || s_committed || s_record.phase != SV_UI_ASSET_PHASE_STAGING)
        return ESP_ERR_INVALID_STATE;
    if(!usb_ota_session_runtime_assets_progress(s_writer.status.accepted_size, true))
        return fail_transfer(ESP_FAIL);
    esp_err_t result = sv_ui_asset_writer_finish(&s_writer, now_ms());
    if(result != ESP_OK) return fail_transfer(result);
    read_context_t context = {.partition = s_writer.target_ui};
    const sv_ui_asset_pack_reader_t reader = {
        .read = pack_read, .context = &context, .image_size = s_record.asset_size,
    };
    sv_ui_asset_pack_info_t pack;
    if(sv_ui_asset_pack_validate(&reader, false, &pack) != SV_UI_ASSET_PACK_OK ||
       !sv_ui_asset_metadata_matches_assets(&s_record, s_record.asset_size,
           s_writer.status.verified_sha256, &pack)) return fail_transfer(ESP_ERR_INVALID_RESPONSE);
    s_record.phase = SV_UI_ASSET_PHASE_ASSETS_VERIFIED;
    result = sv_ui_asset_metadata_store(&s_record);
    return result == ESP_OK ? ESP_OK : fail_transfer(result);
}

esp_err_t usb_ui_assets_ota_abort(void)
{
    if(s_committed) return ESP_ERR_INVALID_STATE;
    if(!s_present) return s_abort_result;
    s_record.phase = SV_UI_ASSET_PHASE_ABORTED;
    esp_err_t result = sv_ui_asset_metadata_store(&s_record);
    s_abort_result = result;
    if(s_writer.status.state == SV_UI_ASSET_WRITER_RECEIVING)
        (void)sv_ui_asset_writer_abort(&s_writer);
    /* Even if the record writing fails, the receiving session should be terminated; the host must retain the unknown result journal. */
    s_present = false;
    return result;
}

bool usb_ui_assets_ota_has_bundle(void) { return s_present; }

bool usb_ui_assets_ota_matches_app_begin(size_t size, const uint8_t *sha, size_t sha_length)
{
    if(!s_present) {
        /* The disappearance of the receiving session does not mean the completion of the resource transaction. The disconnected/failed sessions remain in the staging or
         * The aborted pairing cannot be activated after resource verification, even through the old app-only entry. */
        const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
        if(next == NULL || (next->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
                            next->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1)) return false;
        sv_ui_asset_metadata_record_t previous;
        sv_ui_asset_metadata_state_t state;
        if(sv_ui_asset_metadata_load(next->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ? 0U : 1U,
                                    &previous, &state) != ESP_OK) return false;
        return state == SV_UI_ASSET_METADATA_NONE ||
            (state == SV_UI_ASSET_METADATA_VALID && previous.phase == SV_UI_ASSET_PHASE_APP_PREPARED);
    }
    return !s_committed &&
        s_record.phase == SV_UI_ASSET_PHASE_ASSETS_VERIFIED &&
        s_writer.status.state == SV_UI_ASSET_WRITER_VERIFIED &&
        size == s_record.app_size && sha != NULL && sha_length == 32U &&
        memcmp(sha, s_record.app_sha256, 32) == 0;
}

esp_err_t usb_ui_assets_ota_prepare_activation(const esp_partition_t *partition,
    size_t size, const uint8_t sha[32], const uint8_t elf_sha[32])
{
    if(!s_present) return ESP_OK;
    const esp_partition_t *target = target_app();
    if(s_committed || s_record.phase != SV_UI_ASSET_PHASE_ASSETS_VERIFIED ||
       s_writer.status.state != SV_UI_ASSET_WRITER_VERIFIED || !target || !partition ||
       target->address != partition->address || target->size != partition->size ||
       !sv_ui_asset_metadata_matches_app(&s_record, size, sha, elf_sha))
        return ESP_ERR_INVALID_STATE;
    s_record.phase = SV_UI_ASSET_PHASE_APP_PREPARED;
    return sv_ui_asset_metadata_store(&s_record);
}

void usb_ui_assets_ota_activation_committed(void) { if(s_present) s_committed = true; }
