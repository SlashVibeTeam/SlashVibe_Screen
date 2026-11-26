#include "slashvibe_ui_asset_writer.h"

#include <string.h>

#include "esp_ota_ops.h"
#include "mbedtls/sha256.h"

#define APP_SLOT_SIZE 0x300000U

typedef struct {
    const esp_partition_t *source_app;
    const esp_partition_t *target_app;
    const esp_partition_t *target_ui;
} writer_selection_t;

static bool same_partition(const esp_partition_t *a, const esp_partition_t *b)
{
    return a != NULL && b != NULL && a->flash_chip == b->flash_chip &&
        a->type == b->type && a->subtype == b->subtype &&
        a->address == b->address && a->size == b->size &&
        a->erase_size == b->erase_size && a->encrypted == b->encrypted &&
        a->readonly == b->readonly &&
        memcmp(a->label, b->label, sizeof(a->label)) == 0;
}

static bool expected_partition(const esp_partition_t *partition,
                               esp_partition_type_t type,
                               esp_partition_subtype_t subtype,
                               const char *label, uint32_t address,
                               uint32_t size)
{
    return partition != NULL && partition->type == type &&
        partition->subtype == subtype && partition->address == address &&
        partition->size == size &&
        partition->erase_size == SV_UI_ASSET_WRITER_SECTOR_SIZE &&
        !partition->encrypted && !partition->readonly &&
        strncmp(partition->label, label, sizeof(partition->label)) == 0;
}

static esp_err_t select_inactive_pair(writer_selection_t *selection)
{
    static const char *const app_labels[] = {"ota_0", "ota_1"};
    static const char *const ui_labels[] = {"ui_assets_0", "ui_assets_1"};
    static const uint32_t app_addresses[] = {0x090000U, 0x710000U};
    static const uint32_t ui_addresses[] = {0x390000U, 0xA10000U};
    const esp_partition_t *apps[2];
    const esp_partition_t *ui[2];
    for(unsigned index = 0; index < 2U; ++index) {
        const esp_partition_subtype_t app_subtype = index == 0U ?
            ESP_PARTITION_SUBTYPE_APP_OTA_0 : ESP_PARTITION_SUBTYPE_APP_OTA_1;
        apps[index] = esp_partition_find_first(
            ESP_PARTITION_TYPE_APP, app_subtype, app_labels[index]);
        ui[index] = esp_partition_find_first(
            ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
            ui_labels[index]);
        if(!expected_partition(apps[index], ESP_PARTITION_TYPE_APP,
                app_subtype, app_labels[index], app_addresses[index], APP_SLOT_SIZE) ||
           !expected_partition(ui[index], ESP_PARTITION_TYPE_DATA,
                ESP_PARTITION_SUBTYPE_DATA_SPIFFS, ui_labels[index],
                ui_addresses[index], SV_UI_ASSET_WRITER_CAPACITY)) {
            return ESP_ERR_INVALID_STATE;
        }
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    unsigned source;
    if(same_partition(running, apps[0])) source = 0U;
    else if(same_partition(running, apps[1])) source = 1U;
    else return ESP_ERR_INVALID_STATE;
    if(!same_partition(esp_ota_get_boot_partition(), apps[source]) ||
       !same_partition(esp_ota_get_next_update_partition(NULL), apps[1U - source])) {
        return ESP_ERR_INVALID_STATE;
    }
    for(unsigned index = 0; index < 2U; ++index) {
        if(apps[index]->flash_chip != running->flash_chip ||
           ui[index]->flash_chip != running->flash_chip) return ESP_ERR_INVALID_STATE;
    }
    esp_ota_img_states_t state;
    esp_err_t result = esp_ota_get_state_partition(running, &state);
    if(result != ESP_OK) return result;
    if(state != ESP_OTA_IMG_VALID) return ESP_ERR_INVALID_STATE;
    *selection = (writer_selection_t) {
        .source_app = apps[source],
        .target_app = apps[1U - source],
        .target_ui = ui[1U - source],
    };
    return ESP_OK;
}

static esp_err_t fail(sv_ui_asset_writer_t *writer, esp_err_t error)
{
    writer->status.state = SV_UI_ASSET_WRITER_FAILED;
    writer->status.error = error;
    writer->buffered_size = 0U;
    memset(writer->status.verified_sha256, 0, sizeof(writer->status.verified_sha256));
    return error;
}

static esp_err_t validate_current_pair(sv_ui_asset_writer_t *writer)
{
    writer_selection_t selection;
    esp_err_t result = select_inactive_pair(&selection);
    if(result != ESP_OK) return result;
    return same_partition(selection.source_app, writer->source_app) &&
        same_partition(selection.target_app, writer->target_app) &&
        same_partition(selection.target_ui, writer->target_ui) ?
        ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t flush_sector(sv_ui_asset_writer_t *writer)
{
    if(writer->buffered_size == 0U) return ESP_OK;
    esp_err_t result = validate_current_pair(writer);
    if(result != ESP_OK) return result;
    const size_t offset = writer->status.durable_size;
    if(offset % SV_UI_ASSET_WRITER_SECTOR_SIZE != 0U ||
       writer->buffered_size > SV_UI_ASSET_WRITER_SECTOR_SIZE ||
       offset > writer->target_ui->size - SV_UI_ASSET_WRITER_SECTOR_SIZE) {
        return ESP_ERR_INVALID_SIZE;
    }
    /* Even if the erase/write operation fails, the flash may still be modified. Durable writes only proceed if they are successfully completed. */
    writer->status.flash_touched = true;
    result = esp_partition_erase_range(writer->target_ui, offset,
                                       SV_UI_ASSET_WRITER_SECTOR_SIZE);
    if(result != ESP_OK) return result;
    result = esp_partition_write(writer->target_ui, offset, writer->buffer,
                                 writer->buffered_size);
    if(result != ESP_OK) return result;
    writer->status.durable_size += writer->buffered_size;
    writer->buffered_size = 0U;
    return ESP_OK;
}

void sv_ui_asset_writer_init(sv_ui_asset_writer_t *writer)
{
    if(writer != NULL) memset(writer, 0, sizeof(*writer));
}

esp_err_t sv_ui_asset_writer_reset(sv_ui_asset_writer_t *writer)
{
    if(writer == NULL) return ESP_ERR_INVALID_ARG;
    if(writer->status.state == SV_UI_ASSET_WRITER_RECEIVING ||
       writer->status.state == SV_UI_ASSET_WRITER_VERIFYING) return ESP_ERR_INVALID_STATE;
    sv_ui_asset_writer_init(writer);
    return ESP_OK;
}

esp_err_t sv_ui_asset_writer_begin(sv_ui_asset_writer_t *writer,
                                    size_t expected_size,
                                    const uint8_t *expected_sha256,
                                    size_t sha256_size, uint32_t now_ms)
{
    if(writer == NULL) return ESP_ERR_INVALID_ARG;
    if(writer->status.state != SV_UI_ASSET_WRITER_IDLE &&
       writer->status.state != SV_UI_ASSET_WRITER_FAILED &&
       writer->status.state != SV_UI_ASSET_WRITER_ABORTED) return ESP_ERR_INVALID_STATE;
    sv_ui_asset_writer_init(writer);
    if(expected_sha256 == NULL || sha256_size != SV_UI_ASSET_WRITER_SHA256_SIZE) {
        return fail(writer, ESP_ERR_INVALID_ARG);
    }
    if(expected_size == 0U || expected_size > SV_UI_ASSET_WRITER_CAPACITY) {
        return fail(writer, ESP_ERR_INVALID_SIZE);
    }
    writer->status.expected_size = expected_size;
    writer_selection_t selection;
    esp_err_t result = select_inactive_pair(&selection);
    if(result != ESP_OK) return fail(writer, result);
    writer->source_app = selection.source_app;
    writer->target_app = selection.target_app;
    writer->target_ui = selection.target_ui;
    memcpy(writer->status.source_app, selection.source_app->label, 17U);
    memcpy(writer->status.target_app, selection.target_app->label, 17U);
    memcpy(writer->status.target_ui, selection.target_ui->label, 17U);
    memcpy(writer->expected_sha256, expected_sha256, sha256_size);
    writer->last_activity_ms = now_ms;
    writer->status.state = SV_UI_ASSET_WRITER_RECEIVING;
    return ESP_OK;
}

bool sv_ui_asset_writer_poll_timeout(sv_ui_asset_writer_t *writer, uint32_t now_ms)
{
    if(writer == NULL || writer->status.state != SV_UI_ASSET_WRITER_RECEIVING) return false;
    if((uint32_t)(now_ms - writer->last_activity_ms) < SV_UI_ASSET_WRITER_IDLE_TIMEOUT_MS) {
        return false;
    }
    (void)fail(writer, ESP_ERR_TIMEOUT);
    return true;
}

esp_err_t sv_ui_asset_writer_write(sv_ui_asset_writer_t *writer,
                                    size_t offset, const void *data,
                                    size_t size, uint32_t now_ms)
{
    if(writer == NULL) return ESP_ERR_INVALID_ARG;
    if(writer->status.state != SV_UI_ASSET_WRITER_RECEIVING) return ESP_ERR_INVALID_STATE;
    if(sv_ui_asset_writer_poll_timeout(writer, now_ms)) return ESP_ERR_TIMEOUT;
    if(data == NULL || size == 0U || size > SV_UI_ASSET_WRITER_CHUNK_MAX) {
        return fail(writer, ESP_ERR_INVALID_ARG);
    }
    if(offset != writer->status.accepted_size) return fail(writer, ESP_ERR_INVALID_STATE);
    if(size > writer->status.expected_size - writer->status.accepted_size) {
        return fail(writer, ESP_ERR_INVALID_SIZE);
    }
    const uint8_t *bytes = data;
    size_t copied = 0U;
    while(copied < size) {
        size_t count = sizeof(writer->buffer) - writer->buffered_size;
        if(count > size - copied) count = size - copied;
        memcpy(writer->buffer + writer->buffered_size, bytes + copied, count);
        writer->buffered_size += count;
        copied += count;
        if(writer->buffered_size == sizeof(writer->buffer)) {
            esp_err_t result = flush_sector(writer);
            if(result != ESP_OK) return fail(writer, result);
        }
    }
    writer->status.accepted_size += size;
    writer->last_activity_ms = now_ms;
    return ESP_OK;
}

typedef struct {
    const esp_partition_t *partition;
    size_t image_size;
    esp_err_t error;
} pack_read_context_t;

static bool read_pack(void *context, size_t offset, void *buffer, size_t size)
{
    pack_read_context_t *read = context;
    if(read->error != ESP_OK) return false;
    if(size > SV_UI_ASSET_WRITER_SECTOR_SIZE || offset > read->image_size ||
       size > read->image_size - offset) {
        read->error = ESP_ERR_INVALID_SIZE;
        return false;
    }
    read->error = esp_partition_read(read->partition, offset, buffer, size);
    return read->error == ESP_OK;
}

esp_err_t sv_ui_asset_writer_finish(sv_ui_asset_writer_t *writer, uint32_t now_ms)
{
    if(writer == NULL) return ESP_ERR_INVALID_ARG;
    if(writer->status.state != SV_UI_ASSET_WRITER_RECEIVING) return ESP_ERR_INVALID_STATE;
    if(sv_ui_asset_writer_poll_timeout(writer, now_ms)) return ESP_ERR_TIMEOUT;
    if(writer->status.accepted_size != writer->status.expected_size) {
        return fail(writer, ESP_ERR_INVALID_SIZE);
    }
    writer->status.state = SV_UI_ASSET_WRITER_VERIFYING;
    esp_err_t result = validate_current_pair(writer);
    if(result == ESP_OK) result = flush_sector(writer);
    if(result != ESP_OK) return fail(writer, result);

    mbedtls_sha256_context sha;
    uint8_t digest[SV_UI_ASSET_WRITER_SHA256_SIZE];
    mbedtls_sha256_init(&sha);
    if(mbedtls_sha256_starts(&sha, 0) != 0) result = ESP_FAIL;
    for(size_t offset = 0U; result == ESP_OK && offset < writer->status.expected_size;) {
        size_t count = writer->status.expected_size - offset;
        if(count > sizeof(writer->buffer)) count = sizeof(writer->buffer);
        result = esp_partition_read(writer->target_ui, offset, writer->buffer, count);
        if(result == ESP_OK && mbedtls_sha256_update(&sha, writer->buffer, count) != 0) {
            result = ESP_FAIL;
        }
        offset += count;
    }
    if(result == ESP_OK && mbedtls_sha256_finish(&sha, digest) != 0) result = ESP_FAIL;
    mbedtls_sha256_free(&sha);
    if(result != ESP_OK) return fail(writer, result);
    if(memcmp(digest, writer->expected_sha256, sizeof(digest)) != 0) {
        return fail(writer, ESP_ERR_INVALID_CRC);
    }

    pack_read_context_t read_context = {
        .partition = writer->target_ui,
        .image_size = writer->status.expected_size,
        .error = ESP_OK,
    };
    const sv_ui_asset_pack_reader_t reader = {
        .read = read_pack,
        .context = &read_context,
        .image_size = writer->status.expected_size,
    };
    sv_ui_asset_pack_info_t info;
    writer->status.pack_checked = true;
    writer->status.pack_result = sv_ui_asset_pack_validate(&reader, true, &info);
    if(read_context.error != ESP_OK) return fail(writer, read_context.error);
    if(writer->status.pack_result != SV_UI_ASSET_PACK_OK ||
       info.image_size != writer->status.expected_size) return fail(writer, ESP_ERR_INVALID_RESPONSE);
    result = validate_current_pair(writer);
    if(result != ESP_OK) return fail(writer, result);
    memcpy(writer->status.verified_sha256, digest, sizeof(digest));
    writer->status.state = SV_UI_ASSET_WRITER_VERIFIED;
    return ESP_OK;
}

esp_err_t sv_ui_asset_writer_abort(sv_ui_asset_writer_t *writer)
{
    if(writer == NULL) return ESP_ERR_INVALID_ARG;
    if(writer->status.state != SV_UI_ASSET_WRITER_RECEIVING) return ESP_ERR_INVALID_STATE;
    writer->buffered_size = 0U;
    writer->status.state = SV_UI_ASSET_WRITER_ABORTED;
    memset(writer->status.verified_sha256, 0, sizeof(writer->status.verified_sha256));
    return ESP_OK;
}

bool sv_ui_asset_writer_get_status(const sv_ui_asset_writer_t *writer,
                                    sv_ui_asset_writer_status_t *status)
{
    if(writer == NULL || status == NULL) return false;
    *status = writer->status;
    return true;
}
