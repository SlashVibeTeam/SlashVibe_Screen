#include "sv_hostlink_maintenance.h"

static sv_hostlink_maintenance_platform_t s_platform;
esp_err_t sv_hostlink_maintenance_configure(const sv_hostlink_maintenance_platform_t *platform)
{
    if(platform == NULL || platform->set_periodic_suppressed == NULL ||
       platform->controller_command_active == NULL || platform->image_begin == NULL ||
       platform->image_write == NULL || platform->image_commit == NULL || platform->image_clear == NULL ||
       platform->image_abort == NULL || platform->image_release_for_ota == NULL || platform->image_status == NULL)
        return ESP_ERR_INVALID_ARG;
#ifdef SLASHVIBE_OTA_UI
    if(platform->set_workflow == NULL || platform->display_begin == NULL ||
       platform->display_progress == NULL || platform->display_verifying == NULL ||
       platform->display_query == NULL) return ESP_ERR_INVALID_ARG;
#endif
    if(sv_hostlink_maintenance_ready()) {
        return s_platform.set_periodic_suppressed == platform->set_periodic_suppressed &&
               s_platform.controller_command_active == platform->controller_command_active &&
               s_platform.image_begin == platform->image_begin &&
               s_platform.image_write == platform->image_write &&
               s_platform.image_commit == platform->image_commit &&
               s_platform.image_clear == platform->image_clear &&
               s_platform.image_abort == platform->image_abort &&
               s_platform.image_release_for_ota == platform->image_release_for_ota &&
               s_platform.image_status == platform->image_status &&
               s_platform.set_workflow == platform->set_workflow &&
               s_platform.display_begin == platform->display_begin &&
               s_platform.display_progress == platform->display_progress &&
               s_platform.display_verifying == platform->display_verifying &&
               s_platform.display_query == platform->display_query
                   ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_platform = *platform;
    return ESP_OK;
}
const sv_hostlink_maintenance_platform_t *sv_hostlink_maintenance_platform(void) { return &s_platform; }
bool sv_hostlink_maintenance_ready(void) { return s_platform.controller_command_active != NULL; }
uint32_t sv_hostlink_maintenance_display_begin(uint8_t target, size_t expected, uint32_t revision)
{
    return s_platform.display_begin ? s_platform.display_begin(target, expected, revision) : 0;
}
void sv_hostlink_maintenance_display_progress(uint32_t id, size_t written)
{
    if (id && s_platform.display_progress) {
        s_platform.display_progress(id, written);
    }
}
void sv_hostlink_maintenance_display_verifying(uint32_t id)
{
    if (id && s_platform.display_verifying) {
        s_platform.display_verifying(id);
    }
}
void sv_hostlink_maintenance_display_query(uint32_t id, uint32_t running_revision, bool end_sent)
{
    if (id && s_platform.display_query) {
        s_platform.display_query(id, running_revision, end_sent);
    }
}
