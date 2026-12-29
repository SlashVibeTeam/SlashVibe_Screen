#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DISPLAY_LIFECYCLE_PHASE_BOOT = 0,
    DISPLAY_LIFECYCLE_PHASE_NORMAL,
    DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING,
    DISPLAY_LIFECYCLE_PHASE_OTA_FLASHING,
    DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING,
    DISPLAY_LIFECYCLE_PHASE_OTA_DONE,
    DISPLAY_LIFECYCLE_PHASE_OTA_ERROR,
} display_lifecycle_phase_t;

/* The facts are provided by the maintenance module; the display layer is not responsible for confirming firmware or modifying partitions. */
typedef struct {
    bool initialized;
    bool pending_verify;
    bool running_valid;
} display_lifecycle_health_t;

typedef struct {
    void *context;
    void (*read_health)(void *context, display_lifecycle_health_t *out);
    bool (*recovery_notice_pending)(void *context);
    esp_err_t (*acknowledge_recovery_notice)(void *context);
} display_lifecycle_ops_t;

/* In the initialization layer of serial assembly, all callbacks must be provided; the entry table is copied by value, and the context remains valid.
 * When `display` is `NULL`, the default display method is used. After the timer starts, the same assembly can only be repeated.
 * The callback is called by the startup process or the UI task that holds the display lock. It must be well-defined. */
esp_err_t display_lifecycle_init(lv_display_t *display, const display_lifecycle_ops_t *ops);
/* Call for startup/UI owner; the interface for publishing OTA facts is a read-only snapshot, without any operations on LVGL. */
bool display_lifecycle_show_boot(void);
void display_lifecycle_finish_boot(void);
void display_lifecycle_enter_ota(size_t expected_size, const char *partition);
void display_lifecycle_begin_ota_flash(void);
void display_lifecycle_update_ota(size_t written, size_t expected_size);
void display_lifecycle_begin_ota_verification(void);
void display_lifecycle_finish_ota(bool success);
/* TX (2) and RX (3) tasks publish snapshots without waiting for the UI. BEGIN returns a nonzero
 * display generation. A new update or workflow invalidates earlier notifications. A zero
 * running_revision is unconfirmed. end_sent marks an unreconciled END before this QUERY reply. */
uint32_t display_lifecycle_begin_controller_ota(uint8_t target, size_t expected, uint32_t revision);
void display_lifecycle_controller_progress(uint32_t id, size_t written);
void display_lifecycle_controller_verifying(uint32_t id);
void display_lifecycle_controller_query(uint32_t id, uint32_t running_revision, bool end_sent);
bool display_lifecycle_set_workflow(uint8_t phase, uint8_t target, uint8_t ordinal, uint8_t total);
bool display_lifecycle_animation_paused(void);
display_lifecycle_phase_t display_lifecycle_phase(void);
const char *display_lifecycle_phase_name(display_lifecycle_phase_t phase);

#ifdef __cplusplus
}
#endif
