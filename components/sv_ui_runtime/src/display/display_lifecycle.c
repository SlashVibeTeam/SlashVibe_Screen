#include "bsp/display.h"
#include "display_lifecycle.h"
#include "esp_timer.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "esp_err.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "display_lifecycle_phase_rules.h"
#include "sv_system_boot.h"
#include "sv_system_ota.h"
#include "slashvibe_ui_fonts.h"
#include "sv_ui_common_fonts.h"

#define DISPLAY_LIFECYCLE_LOCK_MS 500
#define DISPLAY_LIFECYCLE_TIMER_MS 33
#define DISPLAY_LIFECYCLE_PARTITION_LABEL_MAX 17
#define DISPLAY_LIFECYCLE_RECOVERY_NOTICE_MS 8000
#define DISPLAY_LIFECYCLE_RECOVERY_ACK_RETRY_MS 500
#define DISPLAY_LIFECYCLE_RECOVERY_ACK_MAX_ATTEMPTS 3
#define OTA_DISPLAY_TIMEOUT_US 125000000LL
#define OTA_DISPLAY_NOTICE_US 5000000LL
#define CONTROLLER_CONFIRM_US 12000000LL
#define CONTROLLER_QUERY_GAP_US 3000000LL

typedef enum {
    DISPLAY_OTA_IDLE = 0,
    DISPLAY_OTA_RECEIVING,
    DISPLAY_OTA_FLASHING,
    DISPLAY_OTA_VERIFYING,
    DISPLAY_OTA_DONE,
    DISPLAY_OTA_UNCONFIRMED,
} display_ota_state_t;

typedef struct {
    display_ota_state_t state;
    bool success;
    size_t expected_size;
    size_t written;
    char partition[DISPLAY_LIFECYCLE_PARTITION_LABEL_MAX];
    bool workflow;
    uint8_t workflow_phase, target, ordinal, total;
    int64_t updated_us;
} display_ota_snapshot_t;

static lv_display_t *s_display;
static display_lifecycle_ops_t s_ops;
static sv_system_boot_t s_boot_view;
static atomic_bool s_boot_finish_requested;
static bool s_boot_recovery_notice_active;
static uint32_t s_boot_recovery_notice_started_ms;
static uint32_t s_boot_recovery_ack_last_attempt_ms;
static uint8_t s_boot_recovery_ack_attempts;
static sv_system_ota_t s_ota_view;
static lv_timer_t *s_lifecycle_timer;
static portMUX_TYPE s_state_lock = portMUX_INITIALIZER_UNLOCKED;
static atomic_bool s_animation_paused;
static atomic_bool s_display_ready;
static atomic_bool s_boot_health_check_active;
static display_lifecycle_phase_t s_phase = DISPLAY_LIFECYCLE_PHASE_BOOT;
static bool s_ota_dirty;
static display_ota_snapshot_t s_ota_pending;
static int s_posted_ota_percent = -1;

/* s_state_lock protects the endpoint display. The host owns the result and activation journal. */
static uint32_t s_next_controller_id;
static struct {
    uint32_t id;
    uint32_t revision;
    int64_t first_match_us;
    int64_t last_match_us;
} s_controller;

static void display_lifecycle_timer_cb(lv_timer_t *timer);
static void set_phase(display_lifecycle_phase_t phase);
static bool ensure_ota_view(void);

static bool boot_recovery_notice_elapsed(void)
{
    return !s_boot_recovery_notice_active ||
           lv_tick_elaps(s_boot_recovery_notice_started_ms) >=
               DISPLAY_LIFECYCLE_RECOVERY_NOTICE_MS;
}

static bool boot_recovery_ack_retry_ready(void)
{
    return s_boot_recovery_ack_attempts == 0 ||
           lv_tick_elaps(s_boot_recovery_ack_last_attempt_ms) >=
               DISPLAY_LIFECYCLE_RECOVERY_ACK_RETRY_MS;
}

static void finish_boot_phase_if_current(void)
{
    taskENTER_CRITICAL(&s_state_lock);
    s_phase = display_lifecycle_phase_after_boot_completion(s_phase);
    taskEXIT_CRITICAL(&s_state_lock);
}

static void finish_boot_transition(void)
{
    sv_system_boot_destroy(&s_boot_view);
    s_boot_finish_requested = false;
    s_boot_recovery_notice_active = false;
    finish_boot_phase_if_current();
}

static void set_phase(display_lifecycle_phase_t phase)
{
    taskENTER_CRITICAL(&s_state_lock);
    s_phase = phase;
    taskEXIT_CRITICAL(&s_state_lock);
}

static void refresh_now(void)
{
    if(s_display) {
        lv_refr_now(s_display);
    }
}

static esp_err_t ensure_lifecycle_timer(void)
{
    if(s_lifecycle_timer == NULL) {
        s_lifecycle_timer = lv_timer_create(display_lifecycle_timer_cb, DISPLAY_LIFECYCLE_TIMER_MS, NULL);
    }
    atomic_store_explicit(&s_display_ready, s_lifecycle_timer != NULL, memory_order_release);
    return s_lifecycle_timer != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t display_lifecycle_init(lv_display_t *display, const display_lifecycle_ops_t *ops)
{
    if(ops == NULL || ops->read_health == NULL || ops->recovery_notice_pending == NULL ||
       ops->acknowledge_recovery_notice == NULL) return ESP_ERR_INVALID_ARG;
    lv_display_t *selected = display ? display : lv_display_get_default();
    if(selected == NULL) return ESP_ERR_INVALID_ARG;
    if(s_lifecycle_timer != NULL) {
        return selected == s_display && ops->context == s_ops.context &&
               ops->read_health == s_ops.read_health &&
               ops->recovery_notice_pending == s_ops.recovery_notice_pending &&
               ops->acknowledge_recovery_notice == s_ops.acknowledge_recovery_notice ?
               ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_ops = *ops;
    s_display = selected;
    esp_lcd_panel_handle_t panel = bsp_display_get_panel_handle();
    if(panel) {
        (void)esp_lcd_dpi_panel_set_pattern(panel, MIPI_DSI_PATTERN_NONE);
        (void)esp_lcd_panel_disp_on_off(panel, false);
    }
    return ESP_OK;
}

bool display_lifecycle_show_boot(void)
{
    if(s_display == NULL || s_ops.read_health == NULL) return false;
    set_phase(DISPLAY_LIFECYCLE_PHASE_BOOT);
    s_boot_finish_requested = false;
    s_boot_recovery_notice_active =
        s_ops.recovery_notice_pending(s_ops.context);
    s_boot_recovery_ack_attempts = 0;
    s_boot_recovery_ack_last_attempt_ms = 0;
    if(s_boot_recovery_notice_active) {
        s_boot_recovery_notice_started_ms = lv_tick_get();
    }

    if(bsp_display_lock(DISPLAY_LIFECYCLE_LOCK_MS) != ESP_OK) {
        return false;
    }

    lv_obj_t *screen = lv_screen_active();
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    display_lifecycle_health_t health = {0};
    s_ops.read_health(s_ops.context, &health);
    atomic_store_explicit(&s_boot_health_check_active,
                          health.initialized && health.pending_verify,
                          memory_order_release);
    if(atomic_load_explicit(&s_boot_health_check_active, memory_order_acquire)) {
        const sv_system_ota_presentation_t checking = {
            .phase = SV_SYSTEM_OTA_CHECKING_HEALTH,
        };
        if(!ensure_ota_view() ||
           !sv_system_ota_render(&s_ota_view, &checking)) {
            sv_system_ota_destroy(&s_ota_view);
            bsp_display_unlock();
            return false;
        }
    } else {
        if(!s_boot_view.initialized) {
            const sv_system_boot_config_t config = {
                .recovery_title_font =
                    sv_ui_font_with_cjk_fallback(&lv_font_montserrat_28),
                .recovery_detail_font =
                    sv_ui_font_with_cjk_fallback(&lv_font_montserrat_20),
                .reduced_motion = false,
            };
            if(!sv_system_boot_init(&s_boot_view,
                                            lv_layer_top(),
                                            &config)) {
                bsp_display_unlock();
                return false;
            }
        }
        const sv_system_boot_presentation_t presentation = {
            .recovery_notice = s_boot_recovery_notice_active,
            .recovery_title = "Update failed",
            .recovery_detail = "Previous version restored",
        };
        if(!sv_system_boot_show(&s_boot_view,
                                        &presentation,
                                        lv_tick_get())) {
            sv_system_boot_destroy(&s_boot_view);
            bsp_display_unlock();
            return false;
        }
    }

    esp_err_t timer_result = ensure_lifecycle_timer();
    if(timer_result != ESP_OK) {
        sv_system_boot_destroy(&s_boot_view);
        sv_system_ota_destroy(&s_ota_view);
        bsp_display_unlock();
        return false;
    }
    refresh_now();
    esp_lcd_panel_handle_t panel = bsp_display_get_panel_handle();
    if(panel) {
        (void)esp_lcd_panel_disp_on_off(panel, true);
    }
    bsp_display_unlock();
    return true;
}

void display_lifecycle_finish_boot(void)
{
    if(atomic_load_explicit(&s_boot_health_check_active, memory_order_acquire)) {
        s_boot_finish_requested = true;
        return;
    }
    if(s_boot_recovery_notice_active) {
        if(!boot_recovery_notice_elapsed()) {
            s_boot_finish_requested = true;
            return;
        }
        if(!boot_recovery_ack_retry_ready()) {
            s_boot_finish_requested = true;
            return;
        }

        const esp_err_t ack_result =
            s_ops.acknowledge_recovery_notice(s_ops.context);
        if(ack_result != ESP_OK) {
            s_boot_recovery_ack_attempts++;
            s_boot_recovery_ack_last_attempt_ms = lv_tick_get();
            if(s_boot_recovery_ack_attempts <
               DISPLAY_LIFECYCLE_RECOVERY_ACK_MAX_ATTEMPTS) {
                s_boot_finish_requested = true;
                return;
            }
        }
        s_boot_recovery_notice_active = false;
    }

    if(bsp_display_lock(DISPLAY_LIFECYCLE_LOCK_MS) != ESP_OK) {
        return;
    }

    if(!s_boot_view.initialized || s_boot_view.root == NULL ||
       !lv_obj_is_valid(s_boot_view.root)) {
        sv_system_boot_destroy(&s_boot_view);
        finish_boot_phase_if_current();
        bsp_display_unlock();
        return;
    }
    if(s_boot_view.exit_requested) {
        bsp_display_unlock();
        return;
    }

    sv_system_boot_request_exit(&s_boot_view, lv_tick_get());
    if(sv_system_boot_is_complete(&s_boot_view)) {
        finish_boot_transition();
    }
    bsp_display_unlock();
}

static void cancel_boot_transition_for_ota(void)
{
    /* This helper only runs from the LVGL lifecycle timer. Taking the display
     * lock here would re-enter the lock already owned by the LVGL worker. */
    sv_system_boot_destroy(&s_boot_view);
    s_boot_finish_requested = false;
    s_boot_recovery_notice_active = false;
}

static int ota_percent(size_t written, size_t expected_size)
{
    if(expected_size == 0) {
        return 0;
    }

    int percent = (int)(((uint64_t)written * 100ULL) / (uint64_t)expected_size);
    if(percent > 100) {
        percent = 100;
    }
    if(percent < 0) {
        percent = 0;
    }
    return percent;
}

static bool ensure_ota_view(void)
{
    if(s_ota_view.initialized) {
        return true;
    }

    const sv_system_ota_config_t config = {
        .title_font = SV_UI_FONT_SPACE_GROTESK_BOLD_28,
        .status_font = SV_UI_FONT_SPACE_GROTESK_MEDIUM_20,
        .percent_font = SV_UI_FONT_SPACE_GROTESK_BOLD_20,
    };
    return sv_system_ota_init(&s_ota_view,
                                      lv_layer_top(),
                                      &config);
}

static sv_system_ota_phase_t ota_view_phase(const display_ota_snapshot_t *snapshot)
{
    switch (snapshot->state) {
    case DISPLAY_OTA_RECEIVING: return SV_SYSTEM_OTA_RECEIVING;
    case DISPLAY_OTA_FLASHING: return SV_SYSTEM_OTA_INSTALLING;
    case DISPLAY_OTA_VERIFYING: return SV_SYSTEM_OTA_VERIFYING;
    case DISPLAY_OTA_UNCONFIRMED: return SV_SYSTEM_OTA_UNCONFIRMED;
    default: return snapshot->success ? SV_SYSTEM_OTA_READY_TO_RESTART : SV_SYSTEM_OTA_CANCELLED;
    }
}

static bool apply_ota_snapshot(const display_ota_snapshot_t *snapshot)
{
    if(snapshot == NULL || !ensure_ota_view()) return false;
    const sv_system_ota_presentation_t presentation = {
        .workflow = snapshot->workflow,
        .workflow_phase = snapshot->workflow_phase,
        .target = snapshot->target,
        .ordinal = snapshot->ordinal,
        .total = snapshot->total,
        .phase = ota_view_phase(snapshot),
        .partition = snapshot->partition,
        .expected_size = snapshot->expected_size,
        .written = snapshot->written,
    };
    return sv_system_ota_render(&s_ota_view, &presentation);
}

static bool take_ota_snapshot(display_ota_snapshot_t *snapshot)
{
    bool dirty;
    taskENTER_CRITICAL(&s_state_lock);
    dirty = s_ota_dirty;
    if(dirty) {
        *snapshot = s_ota_pending;
        s_ota_dirty = false;
    }
    taskEXIT_CRITICAL(&s_state_lock);
    return dirty;
}

/* Update only the display snapshot. Keep maintenance ownership and outstanding END state. */
static void hide_ota_locked(void)
{
    s_controller.id = 0;
    s_ota_pending = (display_ota_snapshot_t){0};
    s_phase = DISPLAY_LIFECYCLE_PHASE_NORMAL;
    s_posted_ota_percent = -1;
    atomic_store_explicit(&s_animation_paused, false, memory_order_release);
    s_ota_dirty = true;
}

static void check_ota_deadline_locked(void)
{
    const bool workflow = s_ota_pending.workflow;
    const bool warning = s_ota_pending.state == DISPLAY_OTA_UNCONFIRMED;
    if (!workflow && !s_controller.id && !warning) {
        return; /* Local OTA and boot health checks control the P4 update page. */
    }

    const int64_t now = esp_timer_get_time();
    const int64_t age = now - s_ota_pending.updated_us;
    if (warning || (workflow && s_ota_pending.workflow_phase >= 4)) {
        if (age >= OTA_DISPLAY_NOTICE_US) {
            hide_ota_locked();
        }
    } else if (age >= OTA_DISPLAY_TIMEOUT_US) {
        s_controller.id = 0;
        if (workflow) {
            s_ota_pending.workflow_phase = 5;
        }
        s_ota_pending.state = DISPLAY_OTA_UNCONFIRMED;
        s_ota_pending.updated_us = now;
        s_ota_pending.success = false;
        s_phase = DISPLAY_LIFECYCLE_PHASE_OTA_ERROR;
        atomic_store_explicit(&s_animation_paused, false, memory_order_release);
        s_ota_dirty = true;
    }
}

static void display_lifecycle_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    /* Health checks wait for the actual UI to initialize; the mask remains on the top layer, without preventing the underlying UI from being established.
     * The completion/screen clearing messages of the Host should not reveal the application page before the local confirmation is valid. */
    if(atomic_load_explicit(&s_boot_health_check_active, memory_order_acquire)) {
        display_lifecycle_health_t health = {0};
        s_ops.read_health(s_ops.context, &health);
        if(!s_boot_finish_requested || !health.initialized || health.pending_verify ||
           !health.running_valid) {
            return;
        }
        sv_system_ota_hide(&s_ota_view);
        finish_boot_phase_if_current();
        s_boot_finish_requested = false;
        atomic_store_explicit(&s_boot_health_check_active, false, memory_order_release);
    }

    if(s_boot_view.active) {
        sv_system_boot_step(&s_boot_view, lv_tick_get());
        if(sv_system_boot_is_complete(&s_boot_view)) {
            finish_boot_transition();
        }
    }

    if(s_boot_finish_requested &&
       boot_recovery_notice_elapsed() &&
       boot_recovery_ack_retry_ready()) {
        s_boot_finish_requested = false;
        display_lifecycle_finish_boot();
    }

    taskENTER_CRITICAL(&s_state_lock);
    check_ota_deadline_locked();
    taskEXIT_CRITICAL(&s_state_lock);
    display_ota_snapshot_t snapshot;
    if(!take_ota_snapshot(&snapshot)) {
        return;
    }

    switch(snapshot.state) {
        case DISPLAY_OTA_RECEIVING:
        case DISPLAY_OTA_FLASHING:
        case DISPLAY_OTA_VERIFYING:
        case DISPLAY_OTA_DONE:
        case DISPLAY_OTA_UNCONFIRMED:
            cancel_boot_transition_for_ota();
            (void)apply_ota_snapshot(&snapshot);
            break;
        case DISPLAY_OTA_IDLE:
            if(s_ota_view.initialized) sv_system_ota_hide(&s_ota_view);
            break;
        default:
            break;
    }
}

static uint32_t enter_ota(size_t expected_size, const char *partition, uint32_t revision)
{
    char partition_label[DISPLAY_LIFECYCLE_PARTITION_LABEL_MAX] = {0};
    if(partition) {
        snprintf(partition_label, sizeof(partition_label), "%s", partition);
    }

    taskENTER_CRITICAL(&s_state_lock);
    atomic_store_explicit(&s_animation_paused, true, memory_order_release);
    s_controller.id = 0;
    if (revision) {
        if (++s_next_controller_id == 0) {
            ++s_next_controller_id;
        }
        s_controller.id = s_next_controller_id;
        s_controller.revision = revision;
        s_controller.last_match_us = -1;
    }
    const uint32_t id = s_controller.id;
    s_phase = DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING;
    s_ota_pending.state = DISPLAY_OTA_RECEIVING;
    if(s_ota_pending.workflow) s_ota_pending.workflow_phase = 2;
    s_ota_pending.updated_us = esp_timer_get_time();
    s_ota_pending.success = false;
    s_ota_pending.expected_size = expected_size;
    s_ota_pending.written = 0;
    memcpy(s_ota_pending.partition, partition_label, sizeof(s_ota_pending.partition));
    s_posted_ota_percent = -1;
    s_ota_dirty = true;
    taskEXIT_CRITICAL(&s_state_lock);
    return id;
}

void display_lifecycle_enter_ota(size_t expected_size, const char *partition)
{
    (void)enter_ota(expected_size, partition, 0);
}

uint32_t display_lifecycle_begin_controller_ota(uint8_t target, size_t expected, uint32_t revision)
{
    if ((target != 2 && target != 3) || !expected || !revision) {
        return 0;
    }
    return enter_ota(expected, target == 2 ? "TX" : "RX", revision);
}

void display_lifecycle_begin_ota_flash(void)
{
    taskENTER_CRITICAL(&s_state_lock);
    s_phase = DISPLAY_LIFECYCLE_PHASE_OTA_FLASHING;
    s_ota_pending.state = DISPLAY_OTA_FLASHING;
    s_ota_dirty = true;
    taskEXIT_CRITICAL(&s_state_lock);
}

static void update_ota_locked(size_t written, size_t expected_size)
{
    int percent = ota_percent(written, expected_size);
    if(percent % 2 != 0 && percent != 100) {
        return;
    }

    if((s_ota_pending.state == DISPLAY_OTA_RECEIVING ||
        s_ota_pending.state == DISPLAY_OTA_FLASHING) &&
       percent == s_posted_ota_percent) {
        return;
    }
    if(s_phase == DISPLAY_LIFECYCLE_PHASE_OTA_FLASHING) {
        s_ota_pending.state = DISPLAY_OTA_FLASHING;
    } else {
        s_phase = DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING;
        s_ota_pending.state = DISPLAY_OTA_RECEIVING;
    }
    s_ota_pending.success = false;
    s_ota_pending.expected_size = expected_size;
    s_ota_pending.written = written;
    s_ota_pending.updated_us = esp_timer_get_time();
    s_posted_ota_percent = percent;
    s_ota_dirty = true;
}

void display_lifecycle_update_ota(size_t written, size_t expected_size)
{
    taskENTER_CRITICAL(&s_state_lock);
    update_ota_locked(written, expected_size);
    taskEXIT_CRITICAL(&s_state_lock);
}

static void begin_verification_locked(void)
{
    s_phase = DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING;
    s_ota_pending.state = DISPLAY_OTA_VERIFYING;
    if(s_ota_pending.workflow) s_ota_pending.workflow_phase = 3;
    s_ota_pending.updated_us = esp_timer_get_time();
    s_ota_pending.written = s_ota_pending.expected_size;
    s_ota_dirty = true;
}

void display_lifecycle_begin_ota_verification(void)
{
    taskENTER_CRITICAL(&s_state_lock);
    begin_verification_locked();
    taskEXIT_CRITICAL(&s_state_lock);
}

void display_lifecycle_finish_ota(bool success)
{
    /* Keep the terminal overlay visible, but do not leave the UI tick latched
     * after an abort, timeout, or verification failure. */
    atomic_store_explicit(&s_animation_paused, success, memory_order_release);

    taskENTER_CRITICAL(&s_state_lock);
    s_phase = success ? DISPLAY_LIFECYCLE_PHASE_OTA_DONE : DISPLAY_LIFECYCLE_PHASE_OTA_ERROR;
    s_ota_pending.state = DISPLAY_OTA_DONE;
    s_ota_pending.success = success;
    if(s_ota_pending.workflow) s_ota_pending.workflow_phase = success ? 3 : 5;
    s_ota_pending.updated_us = esp_timer_get_time();
    if(success) {
        s_ota_pending.written = s_ota_pending.expected_size;
    }
    s_ota_dirty = true;
    taskEXIT_CRITICAL(&s_state_lock);
}

bool display_lifecycle_set_workflow(uint8_t phase, uint8_t target, uint8_t ordinal, uint8_t total)
{
    if(!atomic_load_explicit(&s_display_ready, memory_order_acquire)) return false;
    taskENTER_CRITICAL(&s_state_lock);
    /* Repeating a workflow stage must preserve progress already reported by the endpoint. */
    if (s_ota_pending.workflow && s_controller.id && phase == 2 &&
        s_ota_pending.workflow_phase == phase && s_ota_pending.target == target &&
        s_ota_pending.ordinal == ordinal && s_ota_pending.total == total) {
        s_ota_pending.updated_us = esp_timer_get_time();
        taskEXIT_CRITICAL(&s_state_lock);
        return true;
    }
    s_controller.id = 0;
    s_ota_pending.workflow = phase != 0;
    s_ota_pending.workflow_phase = phase;
    s_ota_pending.target = target;
    s_ota_pending.ordinal = ordinal;
    s_ota_pending.total = total;
    s_ota_pending.updated_us = esp_timer_get_time();
    s_ota_pending.state = phase == 0 ? DISPLAY_OTA_IDLE :
        (phase == 3 ? DISPLAY_OTA_VERIFYING : (phase >= 4 ? DISPLAY_OTA_DONE : DISPLAY_OTA_RECEIVING));
    s_ota_pending.success = phase == 4;
    if(phase == 1 || phase == 2) { s_ota_pending.written = 0; s_ota_pending.expected_size = 0; }
    s_phase = phase == 0 ? DISPLAY_LIFECYCLE_PHASE_NORMAL :
        (phase == 5 ? DISPLAY_LIFECYCLE_PHASE_OTA_ERROR :
         (phase == 4 ? DISPLAY_LIFECYCLE_PHASE_OTA_DONE :
          (phase == 3 ? DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING : DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING)));
    s_posted_ota_percent = -1;
    s_ota_dirty = true;
    atomic_store_explicit(&s_animation_paused, phase > 0 && phase < 4, memory_order_release);
    taskEXIT_CRITICAL(&s_state_lock);
    return true;
}

void display_lifecycle_controller_progress(uint32_t id, size_t written)
{
    taskENTER_CRITICAL(&s_state_lock);
    if (id && id == s_controller.id && s_ota_pending.state == DISPLAY_OTA_RECEIVING &&
        written > s_ota_pending.written && written <= s_ota_pending.expected_size) {
        /* Every advancing DATA packet shows activity, even between percentage-based redraws. */
        s_ota_pending.written = written;
        s_ota_pending.updated_us = esp_timer_get_time();
        update_ota_locked(written, s_ota_pending.expected_size);
    }
    taskEXIT_CRITICAL(&s_state_lock);
}

void display_lifecycle_controller_verifying(uint32_t id)
{
    taskENTER_CRITICAL(&s_state_lock);
    if (id && id == s_controller.id && s_ota_pending.state == DISPLAY_OTA_RECEIVING) {
        begin_verification_locked();
    }
    taskEXIT_CRITICAL(&s_state_lock);
}

void display_lifecycle_controller_query(uint32_t id, uint32_t running_revision, bool end_sent)
{
    taskENTER_CRITICAL(&s_state_lock);
    if (!id || id != s_controller.id || s_ota_pending.workflow) {
        taskEXIT_CRITICAL(&s_state_lock);
        return;
    }
    /* END may lose its reply. Enter verification from receiving only when reconciling a sent END. */
    if (end_sent && s_ota_pending.state == DISPLAY_OTA_RECEIVING) {
        begin_verification_locked();
    }
    if (s_ota_pending.state == DISPLAY_OTA_VERIFYING) {
        const int64_t now = esp_timer_get_time();
        if (running_revision != s_controller.revision) {
            s_controller.last_match_us = -1;
        } else {
            if (s_controller.last_match_us < 0 ||
                now - s_controller.last_match_us > CONTROLLER_QUERY_GAP_US) {
                s_controller.first_match_us = now;
            }
            s_controller.last_match_us = now;
            if (now - s_controller.first_match_us >= CONTROLLER_CONFIRM_US) {
                hide_ota_locked();
            }
        }
    }
    taskEXIT_CRITICAL(&s_state_lock);
}

bool display_lifecycle_animation_paused(void)
{
    return atomic_load_explicit(&s_boot_health_check_active, memory_order_acquire) ||
           atomic_load_explicit(&s_animation_paused, memory_order_acquire);
}

display_lifecycle_phase_t display_lifecycle_phase(void)
{
    if(atomic_load_explicit(&s_boot_health_check_active, memory_order_acquire)) {
        return DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING;
    }
    display_lifecycle_phase_t phase;
    taskENTER_CRITICAL(&s_state_lock);
    phase = s_phase;
    taskEXIT_CRITICAL(&s_state_lock);
    return phase;
}

const char *display_lifecycle_phase_name(display_lifecycle_phase_t phase)
{
    switch(phase) {
    case DISPLAY_LIFECYCLE_PHASE_BOOT:
        return "boot";
    case DISPLAY_LIFECYCLE_PHASE_NORMAL:
        return "normal";
    case DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING:
        return "ota-receiving";
    case DISPLAY_LIFECYCLE_PHASE_OTA_FLASHING:
        return "ota-flashing";
    case DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING:
        return "ota-verifying";
    case DISPLAY_LIFECYCLE_PHASE_OTA_DONE:
        return "ota-done";
    case DISPLAY_LIFECYCLE_PHASE_OTA_ERROR:
        return "ota-error";
    default:
        return "unknown";
    }
}
