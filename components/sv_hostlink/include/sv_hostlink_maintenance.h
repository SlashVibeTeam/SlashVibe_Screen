#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*set_periodic_suppressed)(bool suppressed);
    bool (*controller_command_active)(void);
    bool (*image_begin)(size_t bytes, uint32_t crc);
    bool (*image_write)(size_t offset, const uint8_t *data, size_t length);
    bool (*image_commit)(void);
    bool (*image_clear)(void);
    void (*image_abort)(void);
    bool (*image_release_for_ota)(void);
    void (*image_status)(bool *receiving, bool *visible, size_t *written);
    bool (*set_workflow)(uint8_t phase, uint8_t target, uint8_t ordinal, uint8_t total);
    uint32_t (*display_begin)(uint8_t target, size_t expected, uint32_t revision);
    void (*display_progress)(uint32_t id, size_t written);
    void (*display_verifying)(uint32_t id);
    void (*display_query)(uint32_t id, uint32_t running_revision, bool end_sent);
} sv_hostlink_maintenance_platform_t;
/* The startup layer's serial binding is enabled, and it is copied; the display and maintenance status are provided by the owner.
 * The same entry can be retried, but it cannot be reassigned during operation. Notifications are only displayed in snapshot form, and no operations are performed on LVGL. */
esp_err_t sv_hostlink_maintenance_configure(const sv_hostlink_maintenance_platform_t *platform);
const sv_hostlink_maintenance_platform_t *sv_hostlink_maintenance_platform(void);
bool sv_hostlink_maintenance_ready(void);
/* CDC and TX USB workers publish without blocking. BEGIN returns a local display
 * generation or zero if hidden. QUERY supplies a matched, idle running revision,
 * or zero on disconnect and other states. Pass end_sent as it was before reconciliation. */
uint32_t sv_hostlink_maintenance_display_begin(uint8_t target, size_t expected, uint32_t revision);
void sv_hostlink_maintenance_display_progress(uint32_t id, size_t written);
void sv_hostlink_maintenance_display_verifying(uint32_t id);
void sv_hostlink_maintenance_display_query(uint32_t id, uint32_t running_revision, bool end_sent);
#ifdef __cplusplus
}
#endif
