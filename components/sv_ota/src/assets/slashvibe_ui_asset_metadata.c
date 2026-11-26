#include "slashvibe_ui_asset_metadata.h"

#include <string.h>
#include "esp_ota_ops.h"
#include "esp_partition.h"

enum { RECORD_SIZE = 184, PAGE_SIZE = 4096, META_SIZE = 0x10000 };
#define COMMIT_MARKER 0xA5C35A3CU

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v)
{
    for(unsigned i = 0; i < 4U; ++i) p[i] = (uint8_t)(v >> (8U * i));
}
static uint32_t crc32(const uint8_t *p, size_t length)
{
    uint32_t crc = UINT32_MAX;
    for(size_t i = 0; i < length; ++i) {
        crc ^= p[i];
        for(unsigned bit = 0; bit < 8U; ++bit)
            crc = crc & 1U ? (crc >> 1) ^ 0xEDB88320U : crc >> 1;
    }
    return crc ^ UINT32_MAX;
}
static bool version_valid(const char version[16])
{
    size_t length = 0U;
    while(length < 16U && version[length] != '\0') {
        if((unsigned char)version[length] < 0x21U || (unsigned char)version[length] > 0x7eU) return false;
        ++length;
    }
    if(length == 0U || length == 16U) return false;
    while(length < 16U) if(version[length++] != '\0') return false;
    return true;
}
static bool record_valid(const sv_ui_asset_metadata_record_t *r)
{
    return r != NULL && r->slot < 2U && r->phase >= SV_UI_ASSET_PHASE_STAGING &&
        r->phase <= SV_UI_ASSET_PHASE_ABORTED && r->asset_size > 0U &&
        r->asset_size <= 0x380000U && r->app_size > 0U && r->app_size <= 0x300000U &&
        r->schema == 1U && version_valid(r->pack_version);
}
static bool partition_matches(const esp_partition_t *p, unsigned type, unsigned subtype,
                              const char *name, uint32_t address, uint32_t size)
{
    return p != NULL && (unsigned)p->type == type && (unsigned)p->subtype == subtype &&
        strcmp(p->label, name) == 0 && p->address == address && p->size == size &&
        p->erase_size == PAGE_SIZE && !p->encrypted && !p->readonly;
}
static const esp_partition_t *metadata_partition(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        (esp_partition_subtype_t)0x40, "ui_meta");
    return partition_matches(p, ESP_PARTITION_TYPE_DATA, 0x40, "ui_meta", 0xff0000U, META_SIZE) ? p : NULL;
}
static bool same_partition(const esp_partition_t *a, const esp_partition_t *b)
{
    return a != NULL && b != NULL && a->flash_chip == b->flash_chip && a->type == b->type &&
        a->subtype == b->subtype && a->address == b->address && a->size == b->size &&
        a->erase_size == b->erase_size && a->encrypted == b->encrypted &&
        a->readonly == b->readonly && strncmp(a->label, b->label, sizeof(a->label)) == 0;
}
bool sv_ui_asset_metadata_layout_valid(void)
{
    const esp_partition_t *meta = metadata_partition();
    if(meta == NULL) return false;
    static const char *const app[] = {"ota_0", "ota_1"};
    static const char *const ui[] = {"ui_assets_0", "ui_assets_1"};
    static const uint32_t app_addr[] = {0x090000U, 0x710000U};
    static const uint32_t ui_addr[] = {0x390000U, 0xa10000U};
    for(unsigned slot = 0; slot < 2U; ++slot) {
        const esp_partition_t *a = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
            (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 + slot), app[slot]);
        const esp_partition_t *u = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
            ESP_PARTITION_SUBTYPE_DATA_SPIFFS, ui[slot]);
        if(!partition_matches(a, ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0 + slot,
                              app[slot], app_addr[slot], 0x300000U) ||
           !partition_matches(u, ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
                              ui[slot], ui_addr[slot], 0x380000U) ||
           a->flash_chip != meta->flash_chip || u->flash_chip != meta->flash_chip) return false;
    }
    return true;
}
static void encode(const sv_ui_asset_metadata_record_t *r, uint8_t bytes[RECORD_SIZE])
{
    memset(bytes, 0, RECORD_SIZE);
    memcpy(bytes, "SVUR", 4); bytes[4] = 1U; bytes[6] = RECORD_SIZE;
    put32(bytes + 8, r->generation); put32(bytes + 12, r->phase); put32(bytes + 16, r->slot);
    put32(bytes + 20, r->asset_size); put32(bytes + 24, r->app_size); put32(bytes + 28, r->schema);
    memcpy(bytes + 32, r->app_sha256, 32); memcpy(bytes + 64, r->app_elf_sha256, 32);
    memcpy(bytes + 96, r->asset_sha256, 32); memcpy(bytes + 128, r->bundle_id, 32);
    memcpy(bytes + 160, r->pack_version, 16);
    put32(bytes + 176, crc32(bytes, 176)); put32(bytes + 180, COMMIT_MARKER);
}
static bool decode(const uint8_t bytes[RECORD_SIZE], unsigned slot, sv_ui_asset_metadata_record_t *r)
{
    if(memcmp(bytes, "SVUR", 4) != 0 || bytes[4] != 1U || bytes[5] != 0U ||
       bytes[6] != RECORD_SIZE || bytes[7] != 0U || u32(bytes + 8) == 0U ||
       u32(bytes + 16) != slot || u32(bytes + 176) != crc32(bytes, 176) ||
       u32(bytes + 180) != COMMIT_MARKER) return false;
    *r = (sv_ui_asset_metadata_record_t) {
        .generation = u32(bytes + 8), .phase = (sv_ui_asset_metadata_phase_t)u32(bytes + 12),
        .slot = u32(bytes + 16), .asset_size = u32(bytes + 20), .app_size = u32(bytes + 24),
        .schema = u32(bytes + 28),
    };
    memcpy(r->app_sha256, bytes + 32, 32); memcpy(r->app_elf_sha256, bytes + 64, 32);
    memcpy(r->asset_sha256, bytes + 96, 32); memcpy(r->bundle_id, bytes + 128, 32);
    memcpy(r->pack_version, bytes + 160, 16);
    return record_valid(r);
}
typedef struct {
    uint8_t bytes[2][RECORD_SIZE];
    sv_ui_asset_metadata_record_t records[2];
    bool valid[2], blank[2];
    int latest;
    sv_ui_asset_metadata_state_t state;
} page_pair_t;

static esp_err_t read_pair(const esp_partition_t *p, unsigned slot, page_pair_t *pair)
{
    memset(pair, 0, sizeof(*pair)); pair->latest = -1;
    for(unsigned page = 0; page < 2U; ++page) {
        pair->blank[page] = true;
        for(size_t offset = 0U; offset < PAGE_SIZE; offset += 256U) {
            uint8_t bytes[256];
            esp_err_t result = esp_partition_read(p, slot * 2U * PAGE_SIZE + page * PAGE_SIZE + offset,
                                                  bytes, sizeof(bytes));
            if(result != ESP_OK) return result;
            if(offset == 0U) memcpy(pair->bytes[page], bytes, RECORD_SIZE);
            for(unsigned i = 0; i < sizeof(bytes); ++i) if(bytes[i] != 0xffU) pair->blank[page] = false;
        }
        pair->valid[page] = decode(pair->bytes[page], slot, &pair->records[page]);
    }
    if(pair->valid[0] && pair->valid[1] && pair->records[0].generation == pair->records[1].generation &&
       memcmp(pair->bytes[0], pair->bytes[1], RECORD_SIZE) != 0) {
        pair->state = SV_UI_ASSET_METADATA_CORRUPT;
    } else if(pair->valid[0] || pair->valid[1]) {
        pair->latest = !pair->valid[0] ? 1 : !pair->valid[1] ? 0 :
            pair->records[1].generation > pair->records[0].generation ? 1 : 0;
        pair->state = SV_UI_ASSET_METADATA_VALID;
    } else pair->state = pair->blank[0] && pair->blank[1] ?
        SV_UI_ASSET_METADATA_NONE : SV_UI_ASSET_METADATA_CORRUPT;
    return ESP_OK;
}
esp_err_t sv_ui_asset_metadata_load(unsigned slot, sv_ui_asset_metadata_record_t *record,
                                  sv_ui_asset_metadata_state_t *state)
{
    if(record != NULL) memset(record, 0, sizeof(*record));
    if(state != NULL) *state = SV_UI_ASSET_METADATA_CORRUPT;
    if(slot > 1U || record == NULL || state == NULL) return ESP_ERR_INVALID_ARG;
    const esp_partition_t *p = metadata_partition();
    if(p == NULL) return ESP_ERR_INVALID_STATE;
    page_pair_t pair;
    esp_err_t result = read_pair(p, slot, &pair);
    if(result != ESP_OK) return result;
    *state = pair.state;
    if(pair.latest >= 0) *record = pair.records[pair.latest];
    return ESP_OK;
}
static bool same_binding(const sv_ui_asset_metadata_record_t *a, const sv_ui_asset_metadata_record_t *b)
{
    return a->slot == b->slot && a->asset_size == b->asset_size && a->app_size == b->app_size &&
        a->schema == b->schema && memcmp(a->app_sha256, b->app_sha256, 32) == 0 &&
        memcmp(a->app_elf_sha256, b->app_elf_sha256, 32) == 0 &&
        memcmp(a->asset_sha256, b->asset_sha256, 32) == 0 &&
        memcmp(a->bundle_id, b->bundle_id, 32) == 0 && memcmp(a->pack_version, b->pack_version, 16) == 0;
}
esp_err_t sv_ui_asset_metadata_store(sv_ui_asset_metadata_record_t *record)
{
    if(!record_valid(record)) return ESP_ERR_INVALID_ARG;
    if(!sv_ui_asset_metadata_layout_valid()) return ESP_ERR_INVALID_STATE;
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    const esp_partition_t *source = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
        (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 + 1U - record->slot),
        record->slot == 1U ? "ota_0" : "ota_1");
    const esp_partition_t *target = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
        (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 + record->slot),
        record->slot == 1U ? "ota_1" : "ota_0");
    if(!same_partition(running, source) || !same_partition(boot, source) ||
       !same_partition(esp_ota_get_next_update_partition(NULL), target)) return ESP_ERR_INVALID_STATE;
    esp_ota_img_states_t image_state;
    esp_err_t result = esp_ota_get_state_partition(running, &image_state);
    if(result != ESP_OK) return result;
    if(image_state != ESP_OTA_IMG_VALID) return ESP_ERR_INVALID_STATE;
    const esp_partition_t *p = metadata_partition();
    page_pair_t pair;
    result = read_pair(p, record->slot, &pair);
    if(result != ESP_OK) return result;
    if(record->phase != SV_UI_ASSET_PHASE_STAGING) {
        if(pair.latest < 0 || !same_binding(record, &pair.records[pair.latest])) return ESP_ERR_INVALID_STATE;
        sv_ui_asset_metadata_phase_t previous = pair.records[pair.latest].phase;
        if(previous == record->phase) {
            record->generation = pair.records[pair.latest].generation;
            return ESP_OK;
        }
        if(record->phase != SV_UI_ASSET_PHASE_ABORTED &&
           !((previous == SV_UI_ASSET_PHASE_STAGING && record->phase == SV_UI_ASSET_PHASE_ASSETS_VERIFIED) ||
             (previous == SV_UI_ASSET_PHASE_ASSETS_VERIFIED && record->phase == SV_UI_ASSET_PHASE_APP_PREPARED)))
            return ESP_ERR_INVALID_STATE;
    }
    /* There is no conflict of same-generation content, but the two-page algebra must remain valid.
     * The reconstruction only erases one page, and the new number must be higher than the number on the unerasued page. It cannot start from 1 again. */
    uint32_t previous_generation = 0U;
    for(unsigned page_index = 0U; page_index < 2U; ++page_index)
        if(pair.valid[page_index] && pair.records[page_index].generation > previous_generation)
            previous_generation = pair.records[page_index].generation;
    if(previous_generation == UINT32_MAX) return ESP_ERR_INVALID_STATE;
    sv_ui_asset_metadata_record_t next = *record;
    next.generation = previous_generation + 1U;
    uint8_t bytes[RECORD_SIZE], verified[RECORD_SIZE];
    encode(&next, bytes);
    unsigned page = pair.latest == 0 ? 1U : 0U;
    size_t offset = record->slot * 2U * PAGE_SIZE + page * PAGE_SIZE;
    result = esp_partition_erase_range(p, offset, PAGE_SIZE);
    if(result == ESP_OK) result = esp_partition_write(p, offset, bytes, 180U);
    if(result == ESP_OK) result = esp_partition_write(p, offset + 180U, bytes + 180U, 4U);
    if(result == ESP_OK) result = esp_partition_read(p, offset, verified, sizeof(verified));
    if(result != ESP_OK) return result;
    if(memcmp(bytes, verified, sizeof(bytes)) != 0) return ESP_ERR_INVALID_CRC;
    *record = next;
    return ESP_OK;
}
bool sv_ui_asset_metadata_matches_app(const sv_ui_asset_metadata_record_t *record,
    size_t size, const uint8_t sha256[32], const uint8_t elf_sha256[32])
{
    return record_valid(record) && sha256 != NULL && elf_sha256 != NULL && size == record->app_size &&
        memcmp(record->app_sha256, sha256, 32) == 0 && memcmp(record->app_elf_sha256, elf_sha256, 32) == 0;
}
bool sv_ui_asset_metadata_matches_assets(const sv_ui_asset_metadata_record_t *record,
    size_t size, const uint8_t sha256[32], const sv_ui_asset_pack_info_t *pack)
{
    return record_valid(record) && sha256 != NULL && pack != NULL && size == record->asset_size &&
        size == pack->image_size && record->schema == pack->schema &&
        memcmp(record->asset_sha256, sha256, 32) == 0 && strcmp(record->pack_version, pack->pack_version) == 0;
}
const char *sv_ui_asset_metadata_phase_name(sv_ui_asset_metadata_state_t state,
    const sv_ui_asset_metadata_record_t *record)
{
    if(state == SV_UI_ASSET_METADATA_NONE) return "none";
    if(state != SV_UI_ASSET_METADATA_VALID || record == NULL) return "corrupt";
    switch(record->phase) {
        case SV_UI_ASSET_PHASE_STAGING: return "staging";
        case SV_UI_ASSET_PHASE_ASSETS_VERIFIED: return "assets_verified";
        case SV_UI_ASSET_PHASE_APP_PREPARED: return "app_prepared";
        case SV_UI_ASSET_PHASE_ABORTED: return "aborted";
        default: return "corrupt";
    }
}
