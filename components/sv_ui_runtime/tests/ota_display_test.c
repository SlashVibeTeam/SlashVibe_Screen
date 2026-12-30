/* Only the simulated UI thread may update views during startup and timer callbacks. */
#include "display_lifecycle.h"
#include "slashvibe_ui_fonts.h"
#include "sv_system_boot.h"
#include "sv_system_ota.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { TX = 2, RX = 3, REVISION = 0x01010083 };
static int64_t s_now_us;
static lv_timer_t s_timer;
static void (*s_callback)(lv_timer_t *);
static bool s_in_ui;
static unsigned s_renders;
static sv_system_ota_view_model_t s_view;
static display_lifecycle_health_t s_health = {.initialized = true, .pending_verify = true};

int64_t esp_timer_get_time(void)
{
    return s_now_us;
}

lv_timer_t *lv_timer_create(void (*callback)(lv_timer_t *), uint32_t period_ms, void *context)
{
    assert(s_in_ui && callback && period_ms && !context && !s_callback);
    s_callback = callback;
    return &s_timer;
}

static void tick(unsigned elapsed_ms)
{
    s_now_us += (int64_t)elapsed_ms * 1000;
    s_in_ui = true;
    s_callback(&s_timer);
    s_in_ui = false;
}

bool sv_system_ota_init(sv_system_ota_t *view, lv_obj_t *parent, const sv_system_ota_config_t *cfg)
{
    assert(s_in_ui && cfg);
    (void)parent;
    view->initialized = true;
    return true;
}

bool sv_system_ota_render(sv_system_ota_t *view, const sv_system_ota_presentation_t *presentation)
{
    assert(s_in_ui && view->initialized);
    ++s_renders;
    return sv_system_ota_present(presentation, &s_view);
}

void sv_system_ota_hide(sv_system_ota_t *view)
{
    assert(s_in_ui && view->initialized);
    s_view.visible = false;
}

void sv_system_ota_destroy(sv_system_ota_t *view)
{
    sv_system_ota_hide(view);
    view->initialized = false;
}

static void read_health(void *context, display_lifecycle_health_t *out)
{
    (void)context;
    *out = s_health;
}

static bool no_notice(void *context)
{
    (void)context;
    return false;
}

static esp_err_t acknowledge(void *context)
{
    (void)context;
    return ESP_OK;
}

static void expect_normal(void)
{
    assert(display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_NORMAL);
    assert(!display_lifecycle_animation_paused() && !s_view.visible);
}

static void expect_verifying(void)
{
    assert(display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING);
    assert(display_lifecycle_animation_paused() && s_view.visible && s_view.percent == 100);
}

static void test_boot_health(void)
{
    static lv_display_t display;
    const display_lifecycle_ops_t ops = {
        .read_health = read_health, .recovery_notice_pending = no_notice,
        .acknowledge_recovery_notice = acknowledge,
    };
    s_in_ui = true;
    assert(display_lifecycle_init(&display, &ops) == ESP_OK);
    assert(display_lifecycle_show_boot());
    display_lifecycle_finish_boot();
    s_in_ui = false;
    assert(display_lifecycle_set_workflow(0, 0, 0, 0));
    tick(130001);
    assert(s_view.visible && !s_view.progress_visible && !strcmp(s_view.title, "Checking update"));
    assert(display_lifecycle_animation_paused());
    s_health.pending_verify = false;
    tick(33);
    assert(s_view.visible && display_lifecycle_animation_paused());
    s_health.running_valid = true;
    tick(33);
    expect_normal();
    puts("PASS boot health blocks timeout and host clear until valid");
}

static uint32_t begin(uint8_t target)
{
    uint32_t id = display_lifecycle_begin_controller_ota(target, 100, REVISION);
    assert(id);
    display_lifecycle_controller_progress(id, 20);
    tick(33);
    assert(display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING);
    assert(display_lifecycle_animation_paused() && s_view.visible && s_view.percent == 20);
    return id;
}

static void query(uint32_t id, uint32_t revision, bool end_sent)
{
    s_now_us += 500000;
    display_lifecycle_controller_query(id, revision, end_sent);
    tick(0);
}

static void late_events(uint32_t id)
{
    unsigned before = s_renders;
    display_lifecycle_controller_progress(id, 100);
    display_lifecycle_controller_verifying(id);
    for (int i = 0; i <= 24; ++i) {
        query(id, REVISION, true);
    }
    assert(s_renders == before);
}

static void finish_observation(uint32_t id)
{
    /* The 24th poll after the first match completes the 12-second interval. */
    for (int i = 0; i < 23; ++i) {
        query(id, REVISION, false);
        expect_verifying();
    }
    query(id, REVISION, false);
    expect_normal();
}

static void test_controller(uint8_t target, bool lost_end_reply)
{
    uint32_t id = begin(target);
    /* Reinstalling the same revision must not dismiss the display while writing. */
    for (int i = 0; i <= 24; ++i) {
        query(id, REVISION, false);
    }
    assert(s_view.visible && display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING);
    display_lifecycle_controller_progress(id, 100);
    if (!lost_end_reply) {
        display_lifecycle_controller_verifying(id);
    }
    query(id, REVISION, lost_end_reply);
    expect_verifying();
    if (!lost_end_reply) {
        /* Restart the confirmation interval after a stale revision or missing reading. */
        for (int i = 0; i < 12; ++i) {
            query(id, REVISION, false);
        }
        query(id, target == TX ? REVISION - 1 : 0, false);
        query(id, REVISION, false);
    }
    finish_observation(id);
    late_events(id);
    expect_normal();
    printf("PASS %s stable revision, lost END reply=%d, late events\n",
           target == TX ? "TX" : "RX", lost_end_reply);
}

static void test_query_gap(void)
{
    uint32_t id = begin(TX);
    display_lifecycle_controller_progress(id, 100);
    display_lifecycle_controller_verifying(id);
    for (int i = 0; i < 12; ++i) {
        query(id, REVISION, false);
    }
    tick(2501);
    query(id, REVISION, false); /* 3001 ms since the last valid reading. */
    finish_observation(id);
    puts("PASS query gap over 3 s restarts the 12 s observation");
}

static void test_slow_transfer(void)
{
    uint32_t id = display_lifecycle_begin_controller_ota(RX, 20000, REVISION);
    assert(id);
    /* One byte per 500 ms stays below the 2% redraw threshold for the first 199.5 seconds. */
    for (unsigned written = 1; written <= 400; ++written) {
        tick(500);
        display_lifecycle_controller_progress(id, written);
        assert(display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING);
        assert(s_view.visible && display_lifecycle_animation_paused());
    }
    tick(33);
    assert(s_view.percent == 2);
    assert(display_lifecycle_set_workflow(0, 0, 0, 0));
    tick(33);
    expect_normal();
    late_events(id);
    puts("PASS sub-percent and odd-percent DATA keep the transfer visible");
}

static void test_timeout(void)
{
    uint32_t stale = begin(TX);
    uint32_t replacement = begin(TX);
    assert(stale != replacement);
    late_events(stale);
    uint32_t active = begin(RX);
    assert(replacement != active);
    late_events(replacement);
    assert(s_view.visible && s_view.percent == 20);
    assert(display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING);
    display_lifecycle_controller_verifying(active);
    tick(124999);
    expect_verifying();
    tick(2);
    assert(s_view.visible && !s_view.progress_visible && strstr(s_view.status, "attention"));
    assert(display_lifecycle_phase() == DISPLAY_LIFECYCLE_PHASE_OTA_ERROR);
    tick(4999);
    assert(s_view.visible);
    tick(2);
    expect_normal();
    late_events(active);
    expect_normal();
    puts("PASS stale controller ignored, timeout warning and bounded return to normal");
}

static void test_workflow(void)
{
    assert(display_lifecycle_set_workflow(2, TX, 1, 2));
    uint32_t id = begin(TX);
    assert(display_lifecycle_set_workflow(2, TX, 1, 2));
    display_lifecycle_controller_progress(id, 80);
    tick(33);
    assert(s_view.visible && s_view.percent == 80);
    display_lifecycle_controller_verifying(id);
    for (int i = 0; i <= 24; ++i) {
        query(id, REVISION, false);
    }
    expect_verifying();
    assert(strstr(s_view.status, "Verifying TX (1/2)"));
    assert(display_lifecycle_set_workflow(4, 0, 0, 2));
    display_lifecycle_controller_progress(id, 100);
    display_lifecycle_controller_verifying(id);
    tick(33);
    assert(s_view.visible && !strcmp(s_view.status, "Update complete"));
    tick(5001);
    expect_normal();

    assert(display_lifecycle_set_workflow(2, RX, 1, 1));
    id = begin(RX);
    assert(display_lifecycle_set_workflow(0, 0, 0, 0));
    tick(33);
    expect_normal();
    late_events(id);
    expect_normal();
    puts("PASS host workflow owns the terminal page");
}

static void test_local_ota(void)
{
    uint32_t stale = begin(RX);
    display_lifecycle_enter_ota(1024, "ota_1");
    display_lifecycle_begin_ota_flash();
    display_lifecycle_begin_ota_verification();
    tick(33);
    expect_verifying();
    late_events(stale);
    tick(130001);
    expect_verifying();
    display_lifecycle_finish_ota(true);
    tick(33);
    assert(s_view.visible && !strcmp(s_view.status, "Ready to restart"));
    puts("PASS P4 verification cannot be dismissed by peripheral updates");
}

int main(void)
{
    test_boot_health();
    late_events(0);
    expect_normal();
    test_controller(TX, false);
    test_controller(TX, true);
    test_controller(RX, false);
    test_controller(RX, true);
    test_query_gap();
    test_slow_transfer();
    test_timeout();
    test_workflow();
    test_local_ota();
}

/* Boot directly into the OTA page without loading fonts or playing the startup animation. */
const lv_font_t lv_font_montserrat_28, lv_font_montserrat_20;
const lv_font_t space_grotesk_700_28, space_grotesk_500_20, space_grotesk_700_20;

const lv_font_t *sv_ui_font_with_cjk_fallback(const lv_font_t *font)
{
    return font;
}

bool sv_system_boot_init(sv_system_boot_t *view, lv_obj_t *parent,
                         const sv_system_boot_config_t *cfg)
{
    (void)view;
    (void)parent;
    (void)cfg;
    return false;
}

bool sv_system_boot_show(sv_system_boot_t *view, const sv_system_boot_presentation_t *p,
                         uint32_t now)
{
    (void)view;
    (void)p;
    (void)now;
    return false;
}

void sv_system_boot_step(sv_system_boot_t *view, uint32_t now)
{
    (void)view;
    (void)now;
}

void sv_system_boot_request_exit(sv_system_boot_t *view, uint32_t now)
{
    (void)view;
    (void)now;
}

bool sv_system_boot_is_complete(const sv_system_boot_t *view)
{
    (void)view;
    return true;
}

void sv_system_boot_destroy(sv_system_boot_t *view)
{
    assert(s_in_ui);
    (void)view;
}
