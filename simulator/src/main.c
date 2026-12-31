#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SDL.h"
#include "lvgl.h"
#include "agent_icons.h"
#include "../assets/slashvibe_sim_agent_logos.h"
#include "../markdown/fixtures.h"
#include "markdown_fonts.h"
#include "sv_dashboard_markdown_fonts.h"
#include "src/drivers/sdl/lv_sdl_mouse.h"
#include "src/drivers/sdl/lv_sdl_mousewheel.h"
#include "src/drivers/sdl/lv_sdl_window.h"
#include "slashvibe_dashboard_lvgl.h"
#include "sv_system_boot.h"
#include "slashvibe_dashboard_lvgl_inspection.h"
#include "slashvibe_dashboard_lvgl_motion_catalog.h"
#include "sv_system_ota.h"
#include "slashvibe_dashboard_lvgl_style_catalog.h"
#include "slashvibe_dashboard_scroll_policy.h"
#include "slashvibe_sim_capture.h"
#include "slashvibe_dashboard_lvgl_internal.h"
#include "slashvibe_sim_scenarios.h"
#include "slashvibe_voice_aurora_runtime.h"
#include "slashvibe_ui_fonts.h"
#include "plugin_switcher_sim.h"

LV_FONT_DECLARE(space_grotesk_500_20);
LV_FONT_DECLARE(space_grotesk_500_24);
LV_FONT_DECLARE(space_grotesk_500_26);
LV_FONT_DECLARE(space_grotesk_500_28);
LV_FONT_DECLARE(space_grotesk_700_18);
LV_FONT_DECLARE(space_grotesk_700_20);
LV_FONT_DECLARE(space_grotesk_700_22);
LV_FONT_DECLARE(space_grotesk_700_24);
LV_FONT_DECLARE(space_grotesk_700_28);
LV_FONT_DECLARE(space_grotesk_700_32);
LV_FONT_DECLARE(space_grotesk_700_44);
LV_FONT_DECLARE(space_grotesk_700_52);
LV_FONT_DECLARE(space_grotesk_500_64);
LV_FONT_DECLARE(slashvibe_font_space_grotesk_28);
LV_FONT_DECLARE(slashvibe_font_geist_regular_20);
LV_FONT_DECLARE(slashvibe_font_geist_regular_24);
LV_FONT_DECLARE(slashvibe_font_geist_regular_28);

typedef struct {
    lv_display_t *display;
    sv_dashboard_lvgl_t *renderer;
    void *renderer_storage;
    sv_system_boot_t boot;
    sv_system_ota_t ota;
    sv_sim_scenario_t scenario;
    sv_sim_scenario_kind_t initial_kind;
    uint32_t now_ms;
    uint32_t rendered_revision;
    bool has_rendered_revision;
    bool paused;
    bool motion_demo_enabled;
    bool segment1_enabled;
    uint32_t segment1_epoch;
    uint8_t motion_demo_stage;
    uint32_t motion_demo_deadline_ms;
    uint8_t metric_demo_step;
    int8_t scroll_hold_direction;
    uint32_t scroll_hold_last_ms;
    uint32_t scroll_hold_remainder_ms;
    bool scroll_hold_activated;
    int8_t navigation_hold_direction;
    uint32_t navigation_next_ms;
    bool key_was_down[SDL_NUM_SCANCODES];
    uint8_t voice_level_index;
    bool key_pressed_pending[SDL_NUM_SCANCODES];
    /* Host session demo: the Mac confirms OPEN after a short round trip. */
    bool host_takeover_pending;
    uint32_t host_takeover_due_ms;
    /* Plugin switcher and the simulated host that feeds it. */
    sv_sim_plugin_switcher_t plugin_switcher;
    sv_sim_plugin_set_t plugin_set;
} simulator_t;

enum {
    MOTION_DEMO_INITIAL = 0,
    MOTION_DEMO_FOCUS_1,
    MOTION_DEMO_FOCUS_2,
    MOTION_DEMO_FOCUS_3,
    MOTION_DEMO_READY,
    MOTION_DEMO_DETAIL,
    MOTION_DEMO_BACK,
};

static simulator_t *s_simulator;

/* Retain short taps that SDL can consume between UI frames. The watcher only
 * queues input; all business and LVGL mutations remain in update_keyboard. */
static int watch_key_down(void *context, SDL_Event *event)
{
    simulator_t *simulator = context;
    if(event->type == SDL_KEYDOWN && !event->key.repeat &&
       event->key.keysym.scancode < SDL_NUM_SCANCODES) {
        simulator->key_pressed_pending[event->key.keysym.scancode] = true;
    }
    return 1;
}

static uint32_t controlled_tick(void)
{
    return s_simulator != NULL ? s_simulator->now_ms : 0U;
}

static bool inspect_renderer(const simulator_t *simulator,
                             sv_dashboard_lvgl_inspection_t *inspection)
{
    return simulator != NULL &&
           sv_dashboard_lvgl_inspect(simulator->renderer, inspection);
}

static bool detail_primary_is_visible(
    const simulator_t *simulator,
    const sv_dashboard_lvgl_inspection_t *inspection)
{
    if(simulator == NULL || inspection == NULL) return false;
    const sv_detail_interaction_t *interaction =
        &simulator->scenario.state.detail_interaction;
    return interaction->document_enabled &&
           -inspection->detail_track_y >= interaction->document_main_start;
}

static void present_voice(simulator_t *simulator, const sv_dashboard_render_state_t *state)
{
    /* Match P4 lifecycle ordering: suppress before rendering a Boot/OTA frame;
     * reconcile the newest recording phase before revealing the overlay. */
    bool suppressed = simulator->boot.active || simulator->ota.active;
    if(suppressed) slashvibe_voice_aurora_runtime_set_suppressed(true, simulator->now_ms);
    slashvibe_voice_aurora_runtime_present(state, simulator->now_ms);
    if(!suppressed) slashvibe_voice_aurora_runtime_set_suppressed(false, simulator->now_ms);
}

static void render_frame(simulator_t *simulator)
{
    const sv_dashboard_render_state_t *state =
        sv_sim_scenario_render_state(&simulator->scenario);
    if(state == NULL) return;
    sv_sim_plugin_switcher_tick(&simulator->plugin_switcher,
                                &simulator->scenario.state.workspace,
                                simulator->now_ms);
    if(simulator->has_rendered_revision &&
       simulator->rendered_revision == state->revision) {
        sv_dashboard_lvgl_tick(simulator->renderer, simulator->now_ms);
        present_voice(simulator, state);
        return;
    }
    sv_dashboard_lvgl_render(simulator->renderer, state, simulator->now_ms);
    if(simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS) {
        sv_dashboard_lvgl_render_diagnostics(
            simulator->renderer,
            sv_sim_scenario_diagnostics_presentation(&simulator->scenario),
            simulator->now_ms);
    }
    simulator->rendered_revision = state->revision;
    simulator->has_rendered_revision = true;
    present_voice(simulator, state);
}

/* Mirrors large_dashboard: a transition can render a question on a tick, so
 * its first option takes the focus only after that frame. */
static bool sync_question_bounds(simulator_t *simulator)
{
    sv_dashboard_state_t *state = &simulator->scenario.state;
    sv_detail_interaction_bounds_t bounds;
    if(state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       !sv_detail_interaction_awaits_question_bounds(&state->detail_interaction) ||
       !sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds)) {
        return false;
    }
    const sv_dashboard_action_t sync = sv_dashboard_action_detail_bounds_changed(bounds);
    return sv_dashboard_reduce(state, &sync) &&
           sv_dashboard_core_present(state, &simulator->scenario.render_state);
}

static void render_scenario(simulator_t *simulator)
{
    render_frame(simulator);
    if(sync_question_bounds(simulator)) render_frame(simulator);
}

static bool apply_semantic_input(simulator_t *simulator,
                                 sv_dashboard_local_input_t input)
{
    if(simulator == NULL) return false;
    sv_dashboard_action_t activity = {
        .kind = SV_DASHBOARD_ACTION_USER_ACTIVITY,
        .value.now_ms = simulator->now_ms,
    };
    (void)sv_dashboard_reduce(&simulator->scenario.state, &activity);
    sv_detail_interaction_bounds_t bounds;
    const sv_detail_interaction_bounds_t *bounds_ptr = NULL;
    if(simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
       sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds)) {
        bounds_ptr = &bounds;
    }
    if(!sv_sim_scenario_apply_input_with_bounds(&simulator->scenario,
                                                input,
                                                bounds_ptr)) {
        return false;
    }
    simulator->has_rendered_revision = false;
    render_scenario(simulator);
    return true;
}

static bool apply_detail_scroll_delta(simulator_t *simulator,
                                      int32_t delta_y)
{
    if(simulator == NULL || delta_y == 0 ||
       simulator->scenario.state.page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        return false;
    }
    sv_detail_interaction_bounds_t bounds;
    const sv_detail_interaction_bounds_t *bounds_ptr =
        sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds) ?
        &bounds : NULL;
    if(!sv_sim_scenario_apply_detail_scroll_delta(&simulator->scenario,
                                                  delta_y,
                                                  bounds_ptr)) {
        return false;
    }
    render_scenario(simulator);
    return true;
}

static bool skip_waiting_question(simulator_t *simulator)
{
    sv_detail_interaction_bounds_t bounds;
    const sv_detail_interaction_bounds_t *detail_bounds =
        sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds) ? &bounds : NULL;
    if(!sv_sim_scenario_apply_detail_input(&simulator->scenario, SV_DETAIL_INPUT_SKIP, detail_bounds)) {
        return false;
    }
    render_scenario(simulator);
    return true;
}

enum {
    SIM_HOST_TAKEOVER_MS = 250,
};

static bool host_session_active(const simulator_t *simulator)
{
    return simulator != NULL &&
           simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
           simulator->scenario.state.detail_interaction.host_session_active;
}

static void publish_interaction(simulator_t *simulator)
{
    sv_dashboard_state_t *state = &simulator->scenario.state;
    if(!++state->revision) ++state->revision;
    (void)sv_dashboard_core_present(state, &simulator->scenario.render_state);
    simulator->has_rendered_revision = false;
    render_scenario(simulator);
}

/* Mirrors large_dashboard: the Mac confirms the takeover (enter) or one of
 * the firmware exit conditions fires (Left, KEY4, question changed or
 * answered on the Mac, disconnect, timeout or rejection). */
static void set_host_session(simulator_t *simulator, bool active)
{
    if(simulator == NULL ||
       simulator->scenario.state.page != SV_DASHBOARD_CORE_PAGE_DETAIL) return;
    simulator->host_takeover_pending = false;
    sv_detail_interaction_set_host_session(
        &simulator->scenario.state.detail_interaction, active);
    publish_interaction(simulator);
}

static void request_host_session(simulator_t *simulator)
{
    if(simulator == NULL ||
       simulator->scenario.state.detail_intent.kind !=
           SV_DASHBOARD_DETAIL_INTENT_OPEN_HOST_SESSION) return;
    simulator->host_takeover_pending = true;
    simulator->host_takeover_due_ms = simulator->now_ms + SIM_HOST_TAKEOVER_MS;
}

static void update_host_takeover(simulator_t *simulator)
{
    if(simulator == NULL || !simulator->host_takeover_pending) return;
    if(simulator->scenario.state.page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        simulator->host_takeover_pending = false;
        return;
    }
    if((int32_t)(simulator->now_ms - simulator->host_takeover_due_ms) < 0) return;
    set_host_session(simulator, true);
}

static bool move_host_focus(simulator_t *simulator, int32_t delta_px)
{
    if(!host_session_active(simulator) ||
       !sv_detail_interaction_move_host_focus(
           &simulator->scenario.state.detail_interaction, delta_px)) return false;
    publish_interaction(simulator);
    return true;
}

static void update_scroll_hold(simulator_t *simulator)
{
    if(host_session_active(simulator)) {
        /* Up/Down scroll the Mac window; on the Screen the frame slides for
         * as long as the key is held, as on the device. */
        const Uint8 *keyboard = SDL_GetKeyboardState(NULL);
        bool up = keyboard[SDL_SCANCODE_UP] != 0;
        bool down = keyboard[SDL_SCANCODE_DOWN] != 0;
        int8_t direction = up == down ? 0 : (down ? 1 : -1);
        uint32_t elapsed = simulator->now_ms - simulator->scroll_hold_last_ms;
        simulator->scroll_hold_last_ms = simulator->now_ms;
        if(direction != simulator->scroll_hold_direction) {
            simulator->scroll_hold_direction = direction;
            simulator->scroll_hold_remainder_ms = 0U;
            elapsed = 0U;
        }
        if(direction != 0) {
            if(elapsed > SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS) {
                elapsed = SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS;
            }
            const uint32_t scaled = elapsed * SV_DETAIL_HOST_FOCUS_SPEED_PX_PER_SEC +
                                    simulator->scroll_hold_remainder_ms;
            simulator->scroll_hold_remainder_ms = scaled % 1000U;
            const int32_t delta = (int32_t)(scaled / 1000U);
            if(delta != 0) (void)move_host_focus(simulator, direction * delta);
        }
        simulator->scroll_hold_activated = true;
        return;
    }
    if(simulator == NULL || simulator->scenario.state.page !=
       SV_DASHBOARD_CORE_PAGE_DETAIL) {
        simulator->scroll_hold_direction = 0;
        simulator->scroll_hold_last_ms = 0U;
        simulator->scroll_hold_remainder_ms = 0U;
        simulator->scroll_hold_activated = false;
        return;
    }

    const Uint8 *keyboard = SDL_GetKeyboardState(NULL);
    bool up = keyboard[SDL_SCANCODE_UP] != 0;
    bool down = keyboard[SDL_SCANCODE_DOWN] != 0;
    int8_t direction = up == down ? 0 : (down ? 1 : -1);
    if(direction == 0) {
        int8_t released_direction = simulator->scroll_hold_direction;
        bool activated = simulator->scroll_hold_activated;
        simulator->scroll_hold_direction = 0;
        simulator->scroll_hold_last_ms = 0U;
        simulator->scroll_hold_remainder_ms = 0U;
        simulator->scroll_hold_activated = false;
        if(released_direction != 0 && !activated) {
            (void)apply_semantic_input(
                simulator,
                released_direction > 0 ?
                    SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN :
                    SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
        }
        return;
    }

    if(simulator->scroll_hold_direction != direction) {
        simulator->scroll_hold_direction = direction;
        simulator->scroll_hold_last_ms = simulator->now_ms +
            SV_DASHBOARD_DETAIL_SCROLL_HOLD_DELAY_MS;
        simulator->scroll_hold_remainder_ms = 0U;
        simulator->scroll_hold_activated = false;
        return;
    }
    if((int32_t)(simulator->now_ms - simulator->scroll_hold_last_ms) < 0) {
        return;
    }

    uint32_t elapsed_ms = simulator->now_ms - simulator->scroll_hold_last_ms;
    simulator->scroll_hold_last_ms = simulator->now_ms;
    simulator->scroll_hold_activated = true;
    if(elapsed_ms > SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS) {
        elapsed_ms = SV_DASHBOARD_DETAIL_SCROLL_MAX_FRAME_MS;
    }
    uint64_t scaled = (uint64_t)elapsed_ms *
                      SV_DASHBOARD_DETAIL_SCROLL_HOLD_SPEED_PX_PER_SEC +
                      simulator->scroll_hold_remainder_ms;
    uint32_t delta_y = (uint32_t)(scaled / 1000U);
    simulator->scroll_hold_remainder_ms = (uint32_t)(scaled % 1000U);
    if(delta_y == 0U) return;
    (void)apply_detail_scroll_delta(simulator,
                                    direction > 0 ? (int32_t)delta_y :
                                                    -(int32_t)delta_y);
}

static void handle_semantic_input(sv_dashboard_local_input_t input, void *user_data)
{
    simulator_t *simulator = user_data;
    (void)apply_semantic_input(simulator, input);
}

static void reset_simulator(simulator_t *simulator,
                            sv_sim_scenario_kind_t kind)
{
    lv_anim_delete_all();
    simulator->initial_kind = kind;
    simulator->metric_demo_step = 0U;
    simulator->has_rendered_revision = false;
    sv_sim_scenario_reset(&simulator->scenario, kind);
    sv_dashboard_lvgl_reset_presentation(simulator->renderer);
    render_scenario(simulator);
}

static bool advance_metric_demo(simulator_t *simulator)
{
    static const struct {
        int64_t api_primary_milli;
        int64_t claude_primary_milli;
        int64_t claude_secondary_milli;
        sv_app_token_health_t api_health;
        sv_app_token_health_t claude_health;
    } steps[] = {
        {391700, 67000, 12000,
         SV_APP_TOKEN_HEALTH_HOT, SV_APP_TOKEN_HEALTH_STALE},
        {284600, 55000, 9000,
         SV_APP_TOKEN_HEALTH_SAFE, SV_APP_TOKEN_HEALTH_SAFE},
        {908400, 83000, 47000,
         SV_APP_TOKEN_HEALTH_HOT, SV_APP_TOKEN_HEALTH_HOT},
    };
    if(simulator == NULL) return false;
    const size_t index = simulator->metric_demo_step %
        (sizeof(steps) / sizeof(steps[0]));
    if(!sv_sim_scenario_update_metric(
           &simulator->scenario, 101U,
           steps[index].api_primary_milli, 71600,
           steps[index].api_health) ||
       !sv_sim_scenario_update_metric(
           &simulator->scenario, 102U,
           steps[index].claude_primary_milli,
           steps[index].claude_secondary_milli,
           steps[index].claude_health)) {
        return false;
    }
    simulator->metric_demo_step++;
    simulator->has_rendered_revision = false;
    render_scenario(simulator);
    return true;
}

static void set_motion_demo_title(simulator_t *simulator, const char *stage)
{
    if(simulator == NULL || simulator->display == NULL || stage == NULL) return;
    char title[192];
    (void)snprintf(title,
                   sizeof(title),
                   "SlashVibe Motion Demo - %s | P pause | D manual | R replay",
                   stage);
    lv_sdl_window_set_title(simulator->display, title);
}

static void start_motion_demo(simulator_t *simulator)
{
    if(simulator == NULL) return;
    simulator->motion_demo_enabled = true;
    simulator->motion_demo_stage = MOTION_DEMO_INITIAL;
    reset_simulator(simulator, SV_SIM_SCENARIO_MOTION_REFERENCE);
    if(simulator->segment1_enabled) {
        simulator->segment1_epoch = simulator->now_ms;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 2600U;
        set_motion_demo_title(simulator, "SEGMENT 1 - intro / WORKING");
        return;
    }
    simulator->motion_demo_deadline_ms = simulator->now_ms + 1200U;
    set_motion_demo_title(simulator, "1/5 LIST - initial WORKING tasks");
}

static bool start_segment1_manual(simulator_t *simulator)
{
    simulator->motion_demo_enabled = false;
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    lv_sdl_window_set_title(simulator->display,
        "SlashVibe New Page Motion - ALL STATES / MANUAL | Arrows navigate | Enter confirm | Space record | R reset");
    return true;
}

static bool segment1_step(simulator_t *simulator)
{
    const uint32_t epoch = simulator->segment1_epoch;
    switch(simulator->motion_demo_stage++) {
    case 0:
        if(!sv_sim_scenario_apply_input(&simulator->scenario, SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT) ||
           !sv_sim_scenario_apply_input(&simulator->scenario, SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT) ||
           !sv_sim_scenario_segment1_waiting(&simulator->scenario, true)) return false;
        simulator->has_rendered_revision = false;
        render_scenario(simulator);
        simulator->motion_demo_deadline_ms = epoch + 5400;
        set_motion_demo_title(simulator, "SEGMENT 1 - row 3 / WAITING");
        break;
    case 1:
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
        /* Simulator fixture starts with A focused. Bind the original document
         * origin before setting its initial focus. */
        sv_detail_interaction_bounds_t bounds;
        if(!sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds)) return false;
        sv_detail_interaction_apply_bounds(&simulator->scenario.state.detail_interaction, &bounds);
        simulator->scenario.state.detail_interaction.waiting_focus = SV_DETAIL_WAITING_OPTIONS;
        simulator->scenario.state.detail_interaction.selected_option_index = 0;
        if(!sv_dashboard_core_present(&simulator->scenario.state, &simulator->scenario.render_state)) return false;
        simulator->has_rendered_revision = false;
        render_scenario(simulator);
        simulator->motion_demo_deadline_ms = epoch + 8200;
        set_motion_demo_title(simulator, "SEGMENT 1 - detail / A selected");
        break;
    case 2:
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN)) return false;
        simulator->motion_demo_deadline_ms = epoch + 11000;
        set_motion_demo_title(simulator, "SEGMENT 1 - B selected / document scroll");
        break;
    case 3:
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return false;
        simulator->motion_demo_deadline_ms = epoch + 11200;
        set_motion_demo_title(simulator, "SEGMENT 1 - return to list");
        break;
    case 4:
        if(!sv_sim_scenario_segment1_waiting(&simulator->scenario, false)) return false;
        simulator->has_rendered_revision = false;
        render_scenario(simulator);
        simulator->motion_demo_deadline_ms = epoch + 14000;
        set_motion_demo_title(simulator, "SEGMENT 1 - all WORKING");
        break;
    default:
        start_motion_demo(simulator);
        break;
    }
    return true;
}

static void update_motion_demo(simulator_t *simulator)
{
    if(simulator == NULL || !simulator->motion_demo_enabled ||
       simulator->paused ||
       (int32_t)(simulator->now_ms - simulator->motion_demo_deadline_ms) < 0) {
        return;
    }

    if(simulator->segment1_enabled) {
        if(!segment1_step(simulator)) {
            simulator->motion_demo_enabled = false;
            fprintf(stderr, "segment1 fixture action failed at stage %u\n", simulator->motion_demo_stage);
            set_motion_demo_title(simulator, "SEGMENT 1 - fixture action FAILED");
        }
        return;
    }

    switch(simulator->motion_demo_stage) {
    case MOTION_DEMO_INITIAL:
        (void)apply_semantic_input(
            simulator, SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT);
        simulator->motion_demo_stage = MOTION_DEMO_FOCUS_1;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 850U;
        set_motion_demo_title(simulator, "2/5 FOCUS - move 1 of 3");
        break;
    case MOTION_DEMO_FOCUS_1:
        (void)apply_semantic_input(
            simulator, SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT);
        simulator->motion_demo_stage = MOTION_DEMO_FOCUS_2;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 850U;
        set_motion_demo_title(simulator, "2/5 FOCUS - move 2 of 3");
        break;
    case MOTION_DEMO_FOCUS_2:
        (void)apply_semantic_input(
            simulator, SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT);
        simulator->motion_demo_stage = MOTION_DEMO_FOCUS_3;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 1200U;
        set_motion_demo_title(simulator, "2/5 FOCUS - move 3 of 3");
        break;
    case MOTION_DEMO_FOCUS_3:
        if(sv_sim_scenario_complete_reference_task(&simulator->scenario)) {
            simulator->has_rendered_revision = false;
            render_scenario(simulator);
        }
        simulator->motion_demo_stage = MOTION_DEMO_READY;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 1600U;
        set_motion_demo_title(simulator, "3/5 STATUS - WORKING to READY");
        break;
    case MOTION_DEMO_READY:
        (void)apply_semantic_input(
            simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL);
        simulator->motion_demo_stage = MOTION_DEMO_DETAIL;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 1800U;
        set_motion_demo_title(simulator, "4/5 PAGE - LIST to DETAIL");
        break;
    case MOTION_DEMO_DETAIL:
        (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
        simulator->motion_demo_stage = MOTION_DEMO_BACK;
        simulator->motion_demo_deadline_ms = simulator->now_ms + 1800U;
        set_motion_demo_title(simulator, "5/5 PAGE - DETAIL to LIST");
        break;
    case MOTION_DEMO_BACK:
    default:
        start_motion_demo(simulator);
        break;
    }
}

static bool key_pressed(const simulator_t *simulator,
                        const Uint8 *keyboard,
                        SDL_Scancode key)
{
    return simulator->key_pressed_pending[key] ||
        (keyboard[key] != 0 && !simulator->key_was_down[key]);
}

static void finish_keyboard(simulator_t *simulator, const Uint8 *keyboard)
{
    for(size_t index = 0U; index < SDL_NUM_SCANCODES; ++index) {
        simulator->key_was_down[index] = keyboard[index] != 0;
        simulator->key_pressed_pending[index] = false;
    }
}

/* KEY4 (K or 4) opens the plugin switcher; while it is open, or a plugin
 * covers the Dashboard, the arrows, Enter (KEY2) and 3 (KEY3) go to it.
 * O cycles the simulated host's plugin set. Returns true when the keys were
 * the switcher's. */
static bool plugin_press(simulator_t *simulator, sv_plugin_switcher_input_t input);

static bool update_plugin_switcher_keyboard(simulator_t *simulator, const Uint8 *keyboard)
{
    sv_sim_plugin_switcher_t *plugins = &simulator->plugin_switcher;
    if(key_pressed(simulator, keyboard, SDL_SCANCODE_O)) {
        simulator->plugin_set = (sv_sim_plugin_set_t)((simulator->plugin_set + 1) %
                                                      (SV_SIM_PLUGIN_SET_TWENTY + 1));
        sv_sim_plugin_switcher_set_plugins(plugins, simulator->plugin_set, simulator->now_ms);
        return true;
    }
    static const struct {
        SDL_Scancode key;
        sv_plugin_switcher_input_t input;
    } keys[] = {
        {SDL_SCANCODE_K, SV_PLUGIN_SWITCHER_INPUT_KEY4},
        {SDL_SCANCODE_4, SV_PLUGIN_SWITCHER_INPUT_KEY4},
        {SDL_SCANCODE_LEFT, SV_PLUGIN_SWITCHER_INPUT_LEFT},
        {SDL_SCANCODE_RIGHT, SV_PLUGIN_SWITCHER_INPUT_RIGHT},
        {SDL_SCANCODE_UP, SV_PLUGIN_SWITCHER_INPUT_UP},
        {SDL_SCANCODE_DOWN, SV_PLUGIN_SWITCHER_INPUT_DOWN},
        {SDL_SCANCODE_RETURN, SV_PLUGIN_SWITCHER_INPUT_KEY2},
        {SDL_SCANCODE_3, SV_PLUGIN_SWITCHER_INPUT_KEY3},
    };
    const bool covering = plugins->streaming ||
        sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(&plugins->flow);
    for(size_t i = 0U; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        if(!key_pressed(simulator, keyboard, keys[i].key)) continue;
        const bool key4 = keys[i].input == SV_PLUGIN_SWITCHER_INPUT_KEY4;
        if(!key4 && !covering) continue;
        return plugin_press(simulator, keys[i].input);
    }
    return covering;
}

static void update_keyboard(simulator_t *simulator)
{
    if(simulator == NULL) return;
    const Uint8 *keyboard = SDL_GetKeyboardState(NULL);
    if(update_plugin_switcher_keyboard(simulator, keyboard)) {
        finish_keyboard(simulator, keyboard);
        return;
    }
    if(key_pressed(simulator, keyboard, SDL_SCANCODE_P)) {
        simulator->paused = !simulator->paused;
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_PERIOD) &&
              simulator->paused) {
        simulator->now_ms += 30U;
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_D)) {
        simulator->motion_demo_enabled = !simulator->motion_demo_enabled;
        if(simulator->motion_demo_enabled) {
            start_motion_demo(simulator);
        } else {
            lv_sdl_window_set_title(
                simulator->display,
                "SlashVibe Motion Demo - MANUAL | D autoplay | R reset");
        }
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_R)) {
        if(simulator->motion_demo_enabled) {
            start_motion_demo(simulator);
        } else if(simulator->segment1_enabled) {
            if(!start_segment1_manual(simulator)) {
                fprintf(stderr, "segment1 manual reset failed\n");
            }
        } else {
            reset_simulator(simulator, simulator->initial_kind);
        }
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_S)) {
        if(sv_sim_scenario_open_diagnostics(&simulator->scenario)) {
            render_scenario(simulator);
        }
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_T)) {
        if(sv_sim_scenario_cycle_task_state(&simulator->scenario)) {
            simulator->has_rendered_revision = false;
            render_scenario(simulator);
        }
    }

    static const struct {
        SDL_Scancode key;
        sv_sim_scenario_kind_t kind;
    } scenario_keys[] = {
        {SDL_SCANCODE_F1, SV_SIM_SCENARIO_EMPTY},
        {SDL_SCANCODE_F2, SV_SIM_SCENARIO_LIST},
        {SDL_SCANCODE_F3, SV_SIM_SCENARIO_ONE_TASK},
        {SDL_SCANCODE_F4, SV_SIM_SCENARIO_MULTI_TASK},
        {SDL_SCANCODE_F5, SV_SIM_SCENARIO_DONE},
        {SDL_SCANCODE_F6, SV_SIM_SCENARIO_WORKING},
        {SDL_SCANCODE_F7, SV_SIM_SCENARIO_LOADING},
        {SDL_SCANCODE_F8, SV_SIM_SCENARIO_WORKING_OUTPUT},
        {SDL_SCANCODE_F9, SV_SIM_SCENARIO_WAITING},
        {SDL_SCANCODE_F10, SV_SIM_SCENARIO_ERROR},
        {SDL_SCANCODE_I, SV_SIM_SCENARIO_IDLE},
        {SDL_SCANCODE_U, SV_SIM_SCENARIO_UNKNOWN},
        {SDL_SCANCODE_V, SV_SIM_SCENARIO_SPEAKING},
    };
    for(size_t index = 0U;
        index < sizeof(scenario_keys) / sizeof(scenario_keys[0]);
        ++index) {
        if(key_pressed(simulator, keyboard, scenario_keys[index].key)) {
            reset_simulator(simulator, scenario_keys[index].kind);
        }
    }

    if(key_pressed(simulator, keyboard, SDL_SCANCODE_SPACE)) {
        const bool recording = slashvibe_voice_aurora_requested(
            sv_sim_scenario_render_state(&simulator->scenario));
        if(sv_sim_scenario_set_voice_phase(&simulator->scenario,
            recording ? SV_HOST_VOICE_NONE : SV_HOST_VOICE_RECORDING)) {
            simulator->has_rendered_revision = false;
            render_scenario(simulator);
        }
    }
    if(key_pressed(simulator, keyboard, SDL_SCANCODE_G)) {
        simulator->voice_level_index = (simulator->voice_level_index + 1U) % 4U;
    }
    static const float voice_levels[] = {0.0f, 0.3f, 0.65f, 1.0f};
    slashvibe_voice_aurora_runtime_set_audio_level(voice_levels[simulator->voice_level_index]);

    if(key_pressed(simulator, keyboard, SDL_SCANCODE_M)) {
        (void)advance_metric_demo(simulator);
    }


    sv_dashboard_local_input_t input;
    bool has_input = false;
    bool detail = simulator->scenario.state.page ==
                  SV_DASHBOARD_CORE_PAGE_DETAIL;
    if(key_pressed(simulator, keyboard, SDL_SCANCODE_LEFT) ||
       key_pressed(simulator, keyboard, SDL_SCANCODE_ESCAPE)) {
        input = SV_DASHBOARD_LOCAL_INPUT_BACK;
        has_input = true;
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_RIGHT)) {
        input = detail ? SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT :
                         SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL;
        has_input = true;
    } else if(key_pressed(simulator, keyboard, SDL_SCANCODE_RETURN) ||
              key_pressed(simulator, keyboard, SDL_SCANCODE_KP_ENTER)) {
        input = SV_DASHBOARD_LOCAL_INPUT_ACTIVATE;
        has_input = true;
    } else if(detail && key_pressed(simulator, keyboard, SDL_SCANCODE_X)) {
        (void)skip_waiting_question(simulator);
    }
    if(has_input && apply_semantic_input(simulator, input) &&
       input == SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT) {
        request_host_session(simulator);
    }
    /* W: the host reports Windows (toggle back to Mac). */
    if(key_pressed(simulator, keyboard, SDL_SCANCODE_W)) {
        sv_dashboard_state_t *state = &simulator->scenario.state;
        (void)sv_dashboard_state_set_host_platform(state,
            state->host_platform == SV_APP_HOST_PLATFORM_WINDOWS ?
            SV_APP_HOST_PLATFORM_MAC : SV_APP_HOST_PLATFORM_WINDOWS);
        publish_interaction(simulator);
    }
    /* C: the question changes or is answered. N: the host disconnects. */
    if(host_session_active(simulator) &&
       (key_pressed(simulator, keyboard, SDL_SCANCODE_C) ||
        key_pressed(simulator, keyboard, SDL_SCANCODE_N))) {
        set_host_session(simulator, false);
    }

    int8_t navigation_direction = detail ||
        keyboard[SDL_SCANCODE_UP] == keyboard[SDL_SCANCODE_DOWN] ? 0 :
        (keyboard[SDL_SCANCODE_DOWN] != 0 ? 1 : -1);
    if(navigation_direction != simulator->navigation_hold_direction) {
        simulator->navigation_hold_direction = navigation_direction;
        simulator->navigation_next_ms = simulator->now_ms +
                                        SV_DASHBOARD_NAV_HOLD_DELAY_MS;
        if(navigation_direction != 0) {
            (void)apply_semantic_input(
                simulator,
                navigation_direction > 0 ?
                    SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT :
                    SV_DASHBOARD_LOCAL_INPUT_FOCUS_PREV);
        }
    } else if(navigation_direction != 0 &&
              (int32_t)(simulator->now_ms -
                        simulator->navigation_next_ms) >= 0) {
        (void)apply_semantic_input(
            simulator,
            navigation_direction > 0 ?
                SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT :
                SV_DASHBOARD_LOCAL_INPUT_FOCUS_PREV);
        simulator->navigation_next_ms = simulator->now_ms +
                                        SV_DASHBOARD_NAV_HOLD_REPEAT_MS;
    }

    finish_keyboard(simulator, keyboard);
}

static void pump_at(simulator_t *simulator, uint32_t now_ms)
{
    simulator->now_ms = now_ms;
    render_scenario(simulator);
    for(unsigned i = 0U; i < 3U; ++i) {
        (void)lv_timer_handler();
    }
    lv_refr_now(simulator->display);
}

static void render_interactive_frame(simulator_t *simulator)
{
    if(simulator == NULL) return;
    render_scenario(simulator);
    (void)lv_timer_handler();
}

static bool validate_interactive_motion_progression(simulator_t *simulator)
{
    if(simulator == NULL) return false;

    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 1200U);

    sv_dashboard_lvgl_inspection_t before = {0};
    if(!inspect_renderer(simulator, &before) || before.task_count < 2U ||
       !apply_semantic_input(simulator,
                             SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT)) {
        return false;
    }

    pump_at(simulator, simulator->now_ms);
    sv_dashboard_lvgl_inspection_t started = {0};
    int32_t target_y = before.selection_frame.y +
        before.row_marker[1].y - before.row_marker[0].y;
    bool animate = !simulator->renderer->config.reduced_motion;
    if(!inspect_renderer(simulator, &started) ||
       started.selection_transfer_active != animate ||
       started.selection_frame.y != (animate ? before.selection_frame.y : target_y)) {
        return false;
    }

    for(uint32_t elapsed_ms = 0U;
        elapsed_ms < SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS;
        elapsed_ms += 5U) {
        simulator->now_ms += 5U;
        render_interactive_frame(simulator);
    }

    sv_dashboard_lvgl_inspection_t settled = {0};
    return inspect_renderer(simulator, &settled) &&
           !settled.selection_transfer_active &&
           settled.selection_frame.y == target_y &&
           settled.row_focus_mix_q16[0] == 0U &&
           settled.row_focus_mix_q16[1] == 65535U &&
           settled.selection_color_rgb != before.selection_color_rgb;
}

static bool capture_frame(simulator_t *simulator,
                          const char *directory,
                          const char *sequence,
                          uint32_t time_ms)
{
    char path[512];
    int length = snprintf(path,
                          sizeof(path),
                          "%s/%s-%03" PRIu32 ".bmp",
                          directory,
                          sequence,
                          time_ms);
    if(length <= 0 || (size_t)length >= sizeof(path)) return false;
    uint64_t digest = sv_dashboard_lvgl_digest(simulator->renderer);
    printf("sequence=%s t=%" PRIu32 " digest=%016" PRIx64 "\n",
           sequence,
           time_ms,
           digest);
    bool captured = sv_sim_capture_bmp(simulator->display, path,
                                       simulator->plugin_switcher.streaming);
    if(!captured) {
        fprintf(stderr, "capture failed for %s: %s\n", path, SDL_GetError());
    }
    return captured;
}

static bool run_waiting_selection_keyframes(simulator_t *simulator,
                                            const char *directory);

static bool run_sequence(simulator_t *simulator,
                         const char *directory,
                         const char *name,
                         sv_dashboard_local_input_t input,
                         unsigned focus_steps_before)
{
    static const uint32_t standard_times[] = {
        0U, 40U, 80U, 120U, 160U, 240U, 320U,
    };
    static const uint32_t page_times[] = {
        0U, 30U, 60U, 90U, 120U, 180U, 220U, 240U,
    };
    const uint32_t *times = standard_times;
    size_t time_count = sizeof(standard_times) / sizeof(standard_times[0]);
    if(input == SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL) {
        times = page_times;
        time_count = sizeof(page_times) / sizeof(page_times[0]);
    }
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 1200U);
    for(unsigned i = 0U; i < focus_steps_before; ++i) {
        (void)apply_semantic_input(simulator,
                                   SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT);
        pump_at(simulator,
                simulator->now_ms +
                    SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS);
    }
    bool verify_selection_transfer =
        input == SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT &&
        focus_steps_before == 0U;
    sv_dashboard_lvgl_inspection_t before = {0};
    if(verify_selection_transfer &&
       !inspect_renderer(simulator, &before)) return false;
    int32_t previous_selection_y = before.selection_frame.y;
    int32_t target_selection_y = previous_selection_y +
        before.row_marker[1].y - before.row_marker[0].y;
    uint16_t previous_source_mix = before.row_focus_mix_q16[0];
    uint16_t previous_target_mix = before.row_focus_mix_q16[1];
    uint32_t source_selection_color = before.selection_color_rgb;
    uint32_t base = simulator->now_ms;
    (void)apply_semantic_input(simulator, input);
    for(size_t i = 0U; i < time_count; ++i) {
        pump_at(simulator, base + times[i]);
        if(verify_selection_transfer) {
            sv_dashboard_lvgl_inspection_t inspection;
            if(!inspect_renderer(simulator, &inspection)) return false;
            if(!simulator->renderer->config.reduced_motion &&
               times[i] < SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS) {
                if(!inspection.selection_transfer_active ||
                   inspection.selection_frame.y < previous_selection_y ||
                   inspection.selection_frame.y >= target_selection_y ||
                   inspection.row_focus_mix_q16[0] > previous_source_mix ||
                   inspection.row_focus_mix_q16[1] < previous_target_mix) {
                    return false;
                }
            } else if(inspection.selection_transfer_active ||
                      inspection.selection_frame.y != target_selection_y ||
                      inspection.row_focus_mix_q16[0] != 0U ||
                      inspection.row_focus_mix_q16[1] != 65535U ||
                      inspection.selection_color_rgb ==
                          source_selection_color) {
                return false;
            }
            previous_selection_y = inspection.selection_frame.y;
            previous_source_mix = inspection.row_focus_mix_q16[0];
            previous_target_mix = inspection.row_focus_mix_q16[1];
        }
        if(!capture_frame(simulator, directory, name, times[i])) return false;
    }
    return true;
}

static bool run_back_sequence(simulator_t *simulator, const char *directory)
{
    static const uint32_t times[] = {
        0U, 30U, 60U, 90U, 120U, 180U, 220U, 240U,
    };
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 220U);
    (void)apply_semantic_input(simulator,
                               SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL);
    pump_at(simulator, simulator->now_ms + 240U);
    uint32_t base = simulator->now_ms;
    (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
    for(size_t i = 0U; i < sizeof(times) / sizeof(times[0]); ++i) {
        pump_at(simulator, base + times[i]);
        if(!capture_frame(simulator,
                          directory,
                          "page-back",
                          times[i])) return false;
    }
    return true;
}

static bool run_motion_reference_capture(simulator_t *simulator,
                                         const char *directory)
{
    static const uint32_t status_times[] = {
        0U, 80U, 160U, 240U, 320U, 480U,
    };
    static const uint32_t enter_times[] = {
        0U, 60U, 120U, 180U, 240U, SV_DASHBOARD_MOTION_DETAIL_ENTER_MS,
    };
    static const uint32_t exit_times[] = {
        0U, 60U, 120U, 180U, 240U, SV_DASHBOARD_MOTION_DETAIL_EXIT_MS,
    };
    if(simulator == NULL || directory == NULL ||
       !sv_sim_capture_prepare_directory(directory)) return false;

    reset_simulator(simulator, SV_SIM_SCENARIO_MOTION_REFERENCE);
    pump_at(simulator, simulator->now_ms + 320U);
    if(simulator->scenario.state.focus_task_id != 1001U ||
       !capture_frame(simulator, directory,
                      "reference-list-initial", 0U)) return false;

    for(uint8_t step = 0U; step < 3U; ++step) {
        if(!apply_semantic_input(simulator,
                                 SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT)) {
            return false;
        }
        pump_at(simulator,
                simulator->now_ms +
                    SV_DASHBOARD_MOTION_SELECTION_TRANSFER_MS);
    }
    if(simulator->scenario.state.focus_task_id != 1004U ||
       !capture_frame(simulator, directory,
                      "reference-list-focused-working", 0U)) return false;

    uint32_t status_base = simulator->now_ms;
    if(!sv_sim_scenario_complete_reference_task(&simulator->scenario)) {
        return false;
    }
    simulator->has_rendered_revision = false;
    for(size_t index = 0U;
        index < sizeof(status_times) / sizeof(status_times[0]);
        ++index) {
        pump_at(simulator, status_base + status_times[index]);
        if(!capture_frame(simulator, directory,
                          "reference-status-ready",
                          status_times[index])) return false;
    }
    sv_dashboard_lvgl_inspection_t inspection;
    if(!inspect_renderer(simulator, &inspection)) return false;
    if(simulator->scenario.state.focus_task_id != 1004U ||
       inspection.logical_controller_count != 0U ||
       inspection.periodic_controller_count != 0U ||
       inspection.animated_node_count != 0U) {
        fprintf(stderr,
                "motion reference did not settle after status: task=%" PRIu64
                " logical=%u periodic=%u nodes=%u\n",
                simulator->scenario.state.focus_task_id,
                (unsigned)inspection.logical_controller_count,
                (unsigned)inspection.periodic_controller_count,
                (unsigned)inspection.animated_node_count);
        return false;
    }

    uint32_t detail_base = simulator->now_ms;
    if(!apply_semantic_input(simulator,
                             SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) {
        return false;
    }
    for(size_t index = 0U;
        index < sizeof(enter_times) / sizeof(enter_times[0]);
        ++index) {
        pump_at(simulator, detail_base + enter_times[index]);
        if(!capture_frame(simulator, directory,
                          "reference-page-detail",
                          enter_times[index])) return false;
    }
    if(simulator->scenario.state.page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       simulator->scenario.state.detail_task_id != 1004U) return false;

    uint32_t back_base = simulator->now_ms;
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) {
        return false;
    }
    for(size_t index = 0U;
        index < sizeof(exit_times) / sizeof(exit_times[0]);
        ++index) {
        pump_at(simulator, back_base + exit_times[index]);
        if(!capture_frame(simulator, directory,
                          "reference-page-back",
                          exit_times[index])) return false;
    }
    if(!inspect_renderer(simulator, &inspection)) return false;
    bool settled =
        simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_LIST &&
        simulator->scenario.state.focus_task_id == 1004U &&
        inspection.logical_controller_count == 0U &&
        inspection.periodic_controller_count == 0U &&
        inspection.animated_node_count == 0U;
    if(!settled) {
        fprintf(stderr,
                "motion reference did not settle after back: page=%u task=%"
                PRIu64 " logical=%u periodic=%u nodes=%u\n",
                (unsigned)simulator->scenario.state.page,
                simulator->scenario.state.focus_task_id,
                (unsigned)inspection.logical_controller_count,
                (unsigned)inspection.periodic_controller_count,
                (unsigned)inspection.animated_node_count);
    }
    return settled &&
           run_waiting_selection_keyframes(simulator, directory);
}

static bool capture_empty_working_detail(simulator_t *simulator,
                                         const char *directory)
{
    reset_simulator(simulator, SV_SIM_SCENARIO_LOADING);
    pump_at(simulator, simulator->now_ms + 1200U);
    uint32_t base = simulator->now_ms;
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;

    const sv_dashboard_lvgl_detail_page_t *page = &simulator->renderer->detail;
    static const uint32_t times[] = {SV_DASHBOARD_MOTION_DETAIL_ENTER_MS, 3264U};
    for(size_t i = 0U; i < sizeof(times) / sizeof(times[0]); ++i) {
        pump_at(simulator, base + times[i]);
        if(!lv_obj_is_visible(page->working_section_header.root) ||
           lv_obj_is_visible(page->main_steps.root) ||
           lv_obj_is_visible(page->current_spinner) ||
           lv_obj_is_visible(page->body) ||
           !capture_frame(simulator, directory, "empty-working", times[i])) {
            return false;
        }
    }
    return true;
}

static bool capture_diagnostics(simulator_t *simulator, const char *directory)
{
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    if(!sv_sim_scenario_open_diagnostics(&simulator->scenario)) return false;
    render_scenario(simulator);
    pump_at(simulator, simulator->now_ms + 320U);
    if(!capture_frame(simulator, directory, "diagnostics", 320U)) return false;
    return apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK) &&
           simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_LIST;
}

static bool settle_detail(simulator_t *simulator,
                          sv_sim_scenario_kind_t kind)
{
    reset_simulator(simulator, kind);
    pump_at(simulator, simulator->now_ms + 220U);
    if(!apply_semantic_input(simulator,
                             SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) {
        return false;
    }
    pump_at(simulator, simulator->now_ms + 220U);
    if(simulator->scenario.state.page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        return false;
    }
    sv_detail_interaction_bounds_t bounds;
    if(!sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds)) {
        return false;
    }
    sv_dashboard_action_t bounds_changed =
        sv_dashboard_action_detail_bounds_changed(bounds);
    if(!sv_dashboard_reduce(&simulator->scenario.state, &bounds_changed)) {
        /* A question with options has already applied its bounds. */
        return simulator->scenario.state.detail_interaction.is_waiting;
    }
    if(!sv_dashboard_core_present(&simulator->scenario.state,
                                  &simulator->scenario.render_state)) {
        return false;
    }
    simulator->has_rendered_revision = false;
    render_scenario(simulator);
    return true;
}

static bool run_detail_scroll_sequence(simulator_t *simulator,
                                       const char *directory,
                                       const char *name,
                                       bool toward_bottom)
{
    static const uint32_t times[] = {0U, 30U, 60U, 90U, 120U, 180U, 220U};
    if(!settle_detail(simulator, SV_SIM_SCENARIO_MULTI_TASK)) return false;
    if(!toward_bottom) {
        (void)apply_semantic_input(simulator,
                                   SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
        pump_at(simulator, simulator->now_ms + 220U);
    }

    (void)apply_semantic_input(
        simulator,
        toward_bottom ? SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN :
                        SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
    uint32_t base = simulator->now_ms;
    for(size_t i = 0U; i < sizeof(times) / sizeof(times[0]); ++i) {
        pump_at(simulator, base + times[i]);
        if(!capture_frame(simulator, directory, name, times[i])) return false;
    }
    return true;
}

static bool run_detail_scroll_hold_sequence(simulator_t *simulator,
                                            const char *directory)
{
    static const uint32_t times[] = {0U, 50U, 100U};
    if(!settle_detail(simulator, SV_SIM_SCENARIO_DONE)) return false;
    sv_dashboard_lvgl_inspection_t inspection;
    if(!inspect_renderer(simulator, &inspection)) return false;
    int32_t header_y = inspection.detail_header_title.y;
    int32_t initial_track_y = inspection.detail_track_y;
    int32_t previous_track_y = initial_track_y;
    uint32_t base = simulator->now_ms;
    uint32_t previous = 0U;
    for(size_t index = 0U; index < sizeof(times) / sizeof(times[0]); ++index) {
        uint32_t elapsed = times[index];
        uint32_t delta = ((elapsed - previous) *
                          SV_DASHBOARD_DETAIL_SCROLL_HOLD_SPEED_PX_PER_SEC) /
                         1000U;
        int32_t scroll_before =
            simulator->scenario.state.detail_interaction.document_scroll_y;
        if(delta > 0U &&
           !apply_detail_scroll_delta(simulator, (int32_t)delta)) {
            return false;
        }
        pump_at(simulator, base + elapsed);
        if(!inspect_renderer(simulator, &inspection)) return false;
        int32_t scroll_after =
            simulator->scenario.state.detail_interaction.document_scroll_y;
        if((delta == 0U && scroll_after != scroll_before) ||
           (delta > 0U && scroll_after <= scroll_before) ||
           inspection.detail_track_y > initial_track_y ||
           inspection.detail_track_y > previous_track_y ||
           inspection.detail_header_title.y != header_y) {
            fprintf(stderr,
                    "detail hold t=%u scroll=%ld/%ld track=%ld initial=%ld "
                    "previous=%ld header=%ld/%ld\n",
                    (unsigned)elapsed,
                    (long)scroll_after,
                    (long)scroll_before,
                    (long)inspection.detail_track_y,
                    (long)initial_track_y,
                    (long)previous_track_y,
                    (long)inspection.detail_header_title.y,
                    (long)header_y);
            return false;
        }
        if(!capture_frame(simulator,
                          directory,
                          "detail-scroll-hold",
                          elapsed)) {
            return false;
        }
        previous_track_y = inspection.detail_track_y;
        previous = elapsed;
    }
    return true;
}

static bool capture_detail_fixture(simulator_t *simulator,
                                   const char *directory,
                                   sv_sim_scenario_kind_t kind)
{
    char sequence[64];
    int length = snprintf(sequence,
                          sizeof(sequence),
                          "detail-%s",
                          sv_sim_scenario_name(kind));
    if(length <= 0 || (size_t)length >= sizeof(sequence)) return false;
    if(!settle_detail(simulator, kind)) return false;
    if(!capture_frame(simulator, directory, sequence, 220U)) return false;
    if(kind != SV_SIM_SCENARIO_WAITING) return true;

    for(unsigned step = 0U; step < 8U; ++step) {
        if(simulator->scenario.state.detail_interaction.waiting_focus ==
           SV_DETAIL_WAITING_OPTIONS) {
            break;
        }
        if(!apply_semantic_input(simulator,
                                 SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN)) {
            return false;
        }
        pump_at(simulator, simulator->now_ms + 220U);
    }
    if(simulator->scenario.state.detail_interaction.waiting_focus !=
       SV_DETAIL_WAITING_OPTIONS) {
        return false;
    }
    return capture_frame(simulator,
                         directory,
                         "detail-waiting-selected",
                         220U);
}

static bool run_waiting_selection_keyframes(simulator_t *simulator,
                                            const char *directory)
{
    static const uint32_t times[] = {0U, 55U, 110U, 165U, 220U};
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WAITING)) return false;
    /* The first option has the focus on opening. Let its highlight settle. */
    pump_at(simulator, simulator->now_ms + SV_DASHBOARD_MOTION_WAITING_SELECTION_MS);
    for(unsigned step = 0U; step < 8U; ++step) {
        if(simulator->scenario.state.detail_interaction.waiting_focus ==
           SV_DETAIL_WAITING_OPTIONS) {
            break;
        }
        if(!apply_semantic_input(simulator,
                                 SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN)) {
            return false;
        }
        pump_at(simulator, simulator->now_ms + 220U);
    }
    sv_dashboard_lvgl_inspection_t inspection = {0};
    if(simulator->scenario.state.detail_interaction.waiting_focus !=
           SV_DETAIL_WAITING_OPTIONS ||
       !inspect_renderer(simulator, &inspection) ||
       inspection.detail_waiting_selection_active ||
       !capture_frame(simulator,
                      directory,
                      "waiting-focus-a",
                      0U)) {
        return false;
    }

    const sv_dashboard_lvgl_detail_page_t *page = &simulator->renderer->detail;
    lv_obj_t *source_glow = page->waiting_option_glow[0].root;
    lv_obj_t *target_glow = page->waiting_option_glow[1].root;
    const int32_t track_y = inspection.detail_track_y;
    const int32_t thumb_y = inspection.detail_scrollbar_thumb_y;
    const uint64_t initial_option_id = inspection.detail_waiting_selected_option_id;
    if(inspection.detail_waiting_selected_option_index != 0U ||
       lv_obj_get_style_opa(source_glow, 0) != LV_OPA_COVER ||
       lv_obj_get_style_opa(target_glow, 0) != LV_OPA_TRANSP ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN)) {
        return false;
    }

    uint32_t base = simulator->now_ms;
    lv_opa_t previous_source = LV_OPA_COVER;
    lv_opa_t previous_target = LV_OPA_TRANSP;
    for(size_t index = 0U; index < sizeof(times) / sizeof(times[0]); ++index) {
        uint32_t elapsed = times[index];
        pump_at(simulator, base + elapsed);
        if(!inspect_renderer(simulator, &inspection) ||
           inspection.detail_waiting_selected_option_index != 1U ||
           inspection.detail_waiting_selected_option_id == initial_option_id ||
           inspection.detail_waiting_selection_y != lv_obj_get_y(page->waiting_option_container[1]) ||
           inspection.detail_waiting_selection_target_y != inspection.detail_waiting_selection_y ||
           inspection.detail_track_y != track_y ||
           inspection.detail_scrollbar_thumb_y != thumb_y) {
            fprintf(stderr, "waiting focus or document position mismatch at %u ms\n", (unsigned)elapsed);
            return false;
        }

        /* The highlights of each option are fixed at their respective lines. During the A-B cross-gradient, the document does not move. */
        lv_opa_t source = lv_obj_get_style_opa(source_glow, 0);
        lv_opa_t target = lv_obj_get_style_opa(target_glow, 0);
        bool moving = !simulator->renderer->config.reduced_motion &&
            elapsed < SV_DASHBOARD_MOTION_WAITING_SELECTION_MS;
        if(inspection.detail_waiting_selection_active != moving ||
           (moving && elapsed == 0U && (source != LV_OPA_COVER || target != LV_OPA_TRANSP)) ||
           (moving && elapsed > 0U && (source >= previous_source || target <= previous_target ||
                                      source == LV_OPA_TRANSP || target == LV_OPA_COVER)) ||
           (!moving && (source != LV_OPA_TRANSP || target != LV_OPA_COVER))) {
            fprintf(stderr, "waiting selection at %u ms: A=%u B=%u active=%u\n",
                    (unsigned)elapsed, (unsigned)source, (unsigned)target,
                    inspection.detail_waiting_selection_active);
            return false;
        }
        if(!capture_frame(simulator, directory, "waiting-focus-b", elapsed)) return false;
        previous_source = source;
        previous_target = target;
    }
    return true;
}

static bool select_waiting_option(simulator_t *simulator,
                                  uint8_t target_index)
{
    if(simulator == NULL) return false;
    const sv_detail_interaction_t *view = &simulator->scenario.state.detail_interaction;
    if(target_index >= sv_detail_waiting_row_count(view)) return false;
    /* KEY2 is ignored just after a question took the focus by itself. */
    pump_at(simulator, simulator->now_ms + 300U);
    for(unsigned step = 0U; step < 24U; ++step) {
        bool option_focused = view->waiting_focus == SV_DETAIL_WAITING_OPTIONS;
        if(option_focused && view->selected_option_index == target_index) {
            return true;
        }
        sv_dashboard_local_input_t input =
            option_focused && view->selected_option_index > target_index ?
                SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP : SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN;
        if(!apply_semantic_input(simulator, input)) return false;
        pump_at(simulator, simulator->now_ms +
                           SV_DASHBOARD_MOTION_WAITING_SELECTION_MS);
    }
    return false;
}

static bool capture_waiting_question_transition(
    simulator_t *simulator,
    const char *directory,
    const char *sequence,
    uint64_t source_waiting_id,
    uint64_t target_waiting_id,
    int8_t direction)
{
    if(simulator->renderer->config.reduced_motion) {
        sv_dashboard_lvgl_inspection_t inspection;
        return inspect_renderer(simulator, &inspection) &&
               !inspection.detail_waiting_content_active &&
               inspection.detail_waiting_content_bound_id == target_waiting_id &&
               capture_frame(simulator, directory, sequence, 0);
    }
    static const uint32_t times[] = {0U, 80U, 140U, 200U, 270U, 340U};
    const uint32_t base = simulator->now_ms;
    uint64_t previous_bound = source_waiting_id;
    uint8_t bind_count = 0U;
    for(size_t index = 0U; index < sizeof(times) / sizeof(times[0]); ++index) {
        const uint32_t elapsed = times[index];
        pump_at(simulator, base + elapsed);
        sv_dashboard_lvgl_inspection_t inspection;
        if(!inspect_renderer(simulator, &inspection)) return false;
        const bool should_be_active = elapsed < 340U;
        const uint64_t expected_bound = elapsed < 200U ?
            source_waiting_id : target_waiting_id;
        if(inspection.detail_waiting_content_active != should_be_active ||
           inspection.detail_waiting_content_bound_id != expected_bound ||
           inspection.detail_waiting_content_target_id != target_waiting_id ||
           inspection.detail_waiting_content_direction != direction ||
           !detail_primary_is_visible(simulator, &inspection) ||
           inspection.logical_controller_count >
               SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS ||
           inspection.animated_node_count >
               SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) {
            fprintf(stderr,
                    "%s t=%u active=%u bound=%" PRIu64 "/%" PRIu64
                    " target=%" PRIu64 "/%" PRIu64 " direction=%d/%d\n",
                    sequence, (unsigned)elapsed,
                    inspection.detail_waiting_content_active,
                    inspection.detail_waiting_content_bound_id,
                    expected_bound,
                    inspection.detail_waiting_content_target_id,
                    target_waiting_id,
                    inspection.detail_waiting_content_direction,
                    direction);
            return false;
        }
        if(inspection.detail_waiting_content_bound_id != previous_bound) {
            if(elapsed != 200U) return false;
            previous_bound = inspection.detail_waiting_content_bound_id;
            bind_count++;
        }
        if(elapsed == 140U &&
           inspection.detail_waiting_content_y * direction >= 0) return false;
        if(elapsed == 200U &&
           (inspection.detail_waiting_content_y !=
                direction * SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX ||
            inspection.detail_waiting_content_opa != LV_OPA_TRANSP)) {
            return false;
        }
        if(elapsed == 270U &&
           (inspection.detail_waiting_content_y * direction <= 0 ||
            inspection.detail_waiting_content_y * direction >=
                SV_DASHBOARD_MOTION_WAITING_TRANSLATION_PX ||
            inspection.detail_waiting_content_opa <= LV_OPA_TRANSP ||
            inspection.detail_waiting_content_opa >= LV_OPA_COVER)) {
            return false;
        }
        if(elapsed == 340U &&
           (inspection.detail_waiting_content_y != 0 ||
            inspection.detail_waiting_content_opa != LV_OPA_COVER)) {
            return false;
        }
        if(!capture_frame(simulator, directory, sequence, elapsed)) return false;
    }
    return bind_count == 1U;
}

static bool capture_waiting_completion_transition(
    simulator_t *simulator,
    const char *directory,
    uint64_t source_waiting_id)
{
    if(simulator->renderer->config.reduced_motion) {
        sv_dashboard_lvgl_inspection_t inspection;
        return simulator->scenario.waiting_stage == SV_SIM_WAITING_COMPLETED &&
               inspect_renderer(simulator, &inspection) &&
               !inspection.detail_content_transition_active &&
               inspection.detail_waiting_content_bound_id == 0U &&
               capture_frame(simulator, directory, "waiting-complete", 0);
    }
    static const uint32_t times[] = {
        0U, 302U, 377U, 452U, 552U, 652U,
    };
    const uint32_t base = simulator->now_ms;
    for(size_t index = 0U; index < sizeof(times) / sizeof(times[0]); ++index) {
        const uint32_t elapsed = times[index];
        pump_at(simulator, base + elapsed);
        sv_dashboard_lvgl_inspection_t inspection;
        if(!inspect_renderer(simulator, &inspection)) return false;
        const bool should_be_active = elapsed < 652U;
        if(inspection.detail_content_transition_active != should_be_active ||
           inspection.detail_waiting_content_active ||
           !detail_primary_is_visible(simulator, &inspection) ||
           inspection.logical_controller_count >
               SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS ||
           inspection.animated_node_count >
               SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) {
            fprintf(stderr,
                    "waiting-complete t=%u content=%u phase=%u waiting=%u\n",
                    (unsigned)elapsed,
                    inspection.detail_content_transition_active,
                    inspection.detail_content_transition_phase,
                    inspection.detail_waiting_content_active);
            return false;
        }
        if(elapsed < 452U) {
            const sv_dashboard_lvgl_detail_page_t *page = &simulator->renderer->detail;
            if(inspection.detail_waiting_content_bound_id != source_waiting_id) return false;
            if(elapsed == 377U &&
               (lv_obj_get_y(page->main_content_transition) != 0 ||
                lv_obj_get_height(page->main_content_transition) < page->main_content_height)) {
                fprintf(stderr, "Waiting fade does not cover the whole question\n");
                return false;
            }
            /* Keep each visible highlight aligned with its row until the question exits. */
            bool has_highlight = false;
            for(uint8_t i = 0; i < page->waiting_rendered_option_count; ++i) {
                lv_obj_t *glow = page->waiting_option_glow[i].root;
                lv_obj_t *row = page->waiting_option_container[i];
                if(!lv_obj_is_visible(glow) || lv_obj_get_style_opa(glow, 0) == LV_OPA_TRANSP) continue;
                has_highlight = true;
                if(lv_obj_get_y(glow) != lv_obj_get_y(row)) {
                    fprintf(stderr, "waiting exit t=%u row=%u y=%d glow=%d\n",
                            (unsigned)elapsed, (unsigned)i, (int)lv_obj_get_y(row), (int)lv_obj_get_y(glow));
                    return false;
                }
            }
            if(elapsed == 0U && !has_highlight) {
                fprintf(stderr, "waiting exit lost the selected highlight\n");
                return false;
            }
        }
        if(elapsed >= 452U &&
           inspection.detail_waiting_content_bound_id != 0U) return false;
        if(!capture_frame(simulator, directory,
                          "waiting-complete", elapsed)) return false;
    }
    return simulator->scenario.waiting_stage == SV_SIM_WAITING_COMPLETED &&
           simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL;
}

static bool capture_waiting_handoff_prompt(simulator_t *simulator, const char *directory)
{
    sv_dashboard_state_t *state = &simulator->scenario.state;
    uint8_t index = sv_dashboard_state_detail_index(state);
    if(index >= state->workspace.count) return false;
    sv_app_workspace_t workspace = state->workspace;
    ++workspace.sequence;
    ++workspace.last_update_ms;
    sv_host_task_t *task = &workspace.tasks[index];
    task->sequence = workspace.sequence;
    task->state = SV_HOST_TASK_APPROVE;
    task->waiting = (sv_host_waiting_t) {
        .has_waiting = true,
        .can_open_host_session = true,
        .waiting_id = 2401U,
        .question_type = 4,
        .right_action = 4,
        .question = "Review the plan in its original session before continuing.",
    };
    sv_dashboard_action_t snapshot = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(state, &snapshot) ||
       !sv_dashboard_core_present(state, &simulator->scenario.render_state)) return false;
    render_scenario(simulator);
    for(unsigned step = 0; step < 20U; ++step) {
        pump_at(simulator, simulator->now_ms + 40U);
    }
    sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    lv_obj_update_layout(detail->root);
    return !detail->waiting_has_done &&
           lv_obj_has_flag(detail->waiting_question, LV_OBJ_FLAG_HIDDEN) &&
           strcmp(lv_label_get_text(detail->current_step), "Open on Mac") == 0 &&
           detail->content_phase == SV_DASHBOARD_DETAIL_CONTENT_STABLE &&
           capture_frame(simulator, directory, "waiting-open-on-mac", 0);
}

static bool publish_waiting_refresh(simulator_t *simulator, sv_app_workspace_t *workspace)
{
    sv_dashboard_state_t *state = &simulator->scenario.state;
    uint8_t index = sv_dashboard_state_detail_index(state);
    if(index >= workspace->count) return false;
    ++workspace->sequence;
    ++workspace->last_update_ms;
    workspace->tasks[index].sequence = workspace->sequence;
    sv_dashboard_action_t snapshot = sv_dashboard_action_snapshot(workspace);
    if(!sv_dashboard_reduce(state, &snapshot) ||
       !sv_dashboard_core_present(state, &simulator->scenario.render_state)) return false;
    render_scenario(simulator);
    return true;
}

static bool check_waiting_answer_reorder(simulator_t *simulator)
{
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WAITING) ||
       !select_waiting_option(simulator, 0U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE)) return false;
    pump_at(simulator, simulator->now_ms + 800U);
    if(!select_waiting_option(simulator, 0U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       !select_waiting_option(simulator, 7U)) return false;

    sv_dashboard_state_t *state = &simulator->scenario.state;
    sv_detail_interaction_t *view = &state->detail_interaction;
    sv_app_workspace_t workspace = state->workspace;
    uint8_t index = sv_dashboard_state_detail_index(state);
    if(index >= workspace.count) return false;
    sv_host_waiting_t *waiting = &workspace.tasks[index].waiting;
    sv_host_waiting_option_t original_first = waiting->options[0];
    waiting->options[0] = waiting->options[1];
    waiting->options[1] = original_first;

    /* An unselected Other may still have a saved draft for this question. */
    view->adopted_dictation_round = 17U;
    snprintf(view->other_text, sizeof(view->other_text), "Keep this draft");
    if(!publish_waiting_refresh(simulator, &workspace) ||
       view->selected_option_index != 7U || view->checked_options != 0x02U ||
       view->adopted_dictation_round != 17U || strcmp(view->other_text, "Keep this draft")) return false;

    sv_detail_interaction_bounds_t bounds = {0};
    if(!sv_dashboard_lvgl_detail_bounds(simulator->renderer, &bounds)) return false;
    sv_dashboard_action_t enter = sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, bounds);
    if(!sv_dashboard_reduce(state, &enter) ||
       state->detail_intent.kind != SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION ||
       state->detail_intent.choices != 0x02U ||
       state->detail_intent.option_id != original_first.option_id ||
       state->detail_intent.dictation_round != 0U) return false;
    sv_dashboard_action_t reject = sv_dashboard_action_detail_intent_rejected(state->detail_intent.sequence);
    if(!sv_dashboard_reduce(state, &reject) ||
       !select_waiting_option(simulator, 5U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       !select_waiting_option(simulator, 7U) ||
       view->checked_options != 0x22U) return false;

    waiting->options[5].kind = SV_HOST_WAITING_OPTION_NORMAL;
    if(!publish_waiting_refresh(simulator, &workspace) || view->checked_options != 0x02U ||
       view->adopted_dictation_round || view->other_text[0]) return false;

    waiting->options[5].kind = SV_HOST_WAITING_OPTION_OTHER;
    if(!publish_waiting_refresh(simulator, &workspace) ||
       !select_waiting_option(simulator, 5U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       !select_waiting_option(simulator, 7U) || view->checked_options != 0x22U) return false;

    view->adopted_dictation_round = 18U;
    view->other_listening = true;
    snprintf(view->other_text, sizeof(view->other_text), "Remove this draft");
    memmove(&waiting->options[1], &waiting->options[2], 3U * sizeof(waiting->options[0]));
    waiting->options[4] = waiting->options[6];
    waiting->option_count = 5U;
    return publish_waiting_refresh(simulator, &workspace) &&
           view->selected_option_index == 5U && view->checked_options == 0U &&
           view->adopted_dictation_round == 0U && !view->other_listening && !view->other_text[0];
}

static bool waiting_focus_report(const char *name, bool ok)
{
    printf("WAITING_FOCUS %-52s %s\n", name, ok ? "PASS" : "FAIL");
    return ok;
}

static bool waiting_row_is_inside_viewport(simulator_t *simulator, uint8_t index)
{
    const sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    lv_obj_update_layout(detail->root);
    lv_area_t viewport, row;
    lv_obj_get_coords(detail->viewport, &viewport);
    lv_obj_get_coords(detail->waiting_option_container[index], &row);
    return row.y1 >= viewport.y1 && row.y2 <= viewport.y2;
}

static void pump_waiting_transition(simulator_t *simulator)
{
    for(unsigned step = 0U; step < 40U; ++step) {
        pump_at(simulator, simulator->now_ms + 20U);
    }
}

/* The model and the settled frame agree on whether the first row has focus. */
static bool waiting_first_row_focused(simulator_t *simulator, bool expected)
{
    const sv_detail_interaction_t *view = &simulator->scenario.state.detail_interaction;
    const lv_obj_t *glow = simulator->renderer->detail.waiting_option_glow[0].root;
    const bool focused = view->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
                         view->selected_option_index == 0U;
    return focused == expected &&
           lv_obj_get_style_opa(glow, 0) == (expected ? LV_OPA_COVER : LV_OPA_TRANSP);
}

/* Replace the question of the open Detail, as a new host snapshot does. */
static bool publish_waiting_question(simulator_t *simulator, uint64_t waiting_id,
                                     sv_host_task_state_t task_state, const char *question)
{
    sv_app_workspace_t workspace = simulator->scenario.state.workspace;
    const uint8_t index = sv_dashboard_state_detail_index(&simulator->scenario.state);
    if(index >= workspace.count) return false;
    sv_host_task_t *task = &workspace.tasks[index];
    task->state = task_state;
    task->waiting = (sv_host_waiting_t) {
        .has_waiting = true,
        .waiting_id = waiting_id,
        .question_type = 1U,
        .right_action = 3U,
        .option_count = 2U,
        .options = {
            {.option_id = waiting_id * 10U + 1U, .kind = SV_HOST_WAITING_OPTION_NORMAL,
             .label = "Allow"},
            {.option_id = waiting_id * 10U + 2U, .kind = SV_HOST_WAITING_OPTION_NORMAL,
             .label = "Deny"},
        },
    };
    snprintf(task->waiting.question, sizeof(task->waiting.question), "%s", question);
    if(!publish_waiting_refresh(simulator, &workspace)) return false;
    pump_waiting_transition(simulator);
    return true;
}

static bool check_long_question_focus(simulator_t *simulator, const char *directory, bool hold)
{
    static const char question[] =
        "Read all of this first.\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16";
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WAITING) ||
       !publish_waiting_question(simulator, 2501U, SV_HOST_TASK_INPUT, question) ||
       !waiting_first_row_focused(simulator, false) ||
       waiting_row_is_inside_viewport(simulator, 0U) ||
       apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE)) return false;
    if(!hold && !capture_frame(simulator, directory, "waiting-long-question", 0U)) return false;
    const sv_detail_interaction_t *view = &simulator->scenario.state.detail_interaction;
    for(unsigned step = 0U; step < 200U; ++step) {
        const bool moved = hold ? apply_detail_scroll_delta(simulator, 6) :
            apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
        if(!moved) return false;
        pump_at(simulator, simulator->now_ms + 400U);
        const bool focused = view->waiting_focus == SV_DETAIL_WAITING_OPTIONS;
        if(focused != waiting_row_is_inside_viewport(simulator, 0U)) return false;
        if(focused) {
            pump_at(simulator, simulator->now_ms + 400U);
            return waiting_first_row_focused(simulator, true) &&
                   (hold || capture_frame(simulator, directory, "waiting-long-question", 1U));
        }
    }
    return false;
}

/* A new question opens with its first option focused. An approval, or a row
 * still below the viewport, does not take the focus. */
static bool check_waiting_first_focus(simulator_t *simulator, const char *directory)
{
    sv_dashboard_state_t *state = &simulator->scenario.state;
    const sv_detail_interaction_t *view = &state->detail_interaction;

    bool ok = settle_detail(simulator, SV_SIM_SCENARIO_WAITING);
    pump_at(simulator, simulator->now_ms + 400U);
    ok = waiting_focus_report("question opens on the first option",
        ok && waiting_first_row_focused(simulator, true) && view->document_scroll_y == 0 &&
        capture_frame(simulator, directory, "waiting-open", 0U));

    bool step = apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
    pump_waiting_transition(simulator);
    step = step && waiting_first_row_focused(simulator, false) &&
        !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE);
    sv_app_workspace_t workspace = state->workspace;
    step = step && publish_waiting_refresh(simulator, &workspace);
    pump_waiting_transition(simulator);
    ok &= waiting_focus_report("Up returns to the question and stays there",
        step && waiting_first_row_focused(simulator, false));
    step = apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
    pump_at(simulator, simulator->now_ms + 400U);
    ok &= waiting_focus_report("Down returns to the first option",
        step && waiting_first_row_focused(simulator, true));

    step = apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) &&
        simulator->scenario.waiting_drafts[SV_SIM_WAITING_QUESTION_MORNING].choices == 0x01U;
    /* The old question still shows: its geometry must not focus the new one. */
    step = step && (simulator->renderer->config.reduced_motion ||
                    view->waiting_focus == SV_DETAIL_WAITING_QUESTION);
    pump_waiting_transition(simulator);
    ok &= waiting_focus_report("next question focuses its first option",
        step && simulator->renderer->detail.waiting_content_bound_id == 2201U &&
        waiting_first_row_focused(simulator, true) && view->checked_options == 0U &&
        capture_frame(simulator, directory, "waiting-open-next", 0U));

    step = settle_detail(simulator, SV_SIM_SCENARIO_WAITING);
    pump_at(simulator, simulator->now_ms + 400U);
    sv_dashboard_action_t activity = {
        .kind = SV_DASHBOARD_ACTION_USER_ACTIVITY,
        .value.now_ms = simulator->now_ms,
    };
    (void)sv_dashboard_reduce(state, &activity);
    workspace = state->workspace;
    workspace.tasks[sv_dashboard_state_detail_index(state)].waiting.waiting_id = 2801U;
    step = step && publish_waiting_refresh(simulator, &workspace) &&
        view->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
        !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) &&
        !state->waiting_submission.pending;
    pump_at(simulator, simulator->now_ms + 300U);
    ok &= waiting_focus_report("late KEY2 does not answer a replaced question",
        step && apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE));
    ok &= waiting_focus_report("long question waits for the row, one push at a time",
        check_long_question_focus(simulator, directory, false));
    ok &= waiting_focus_report("long question waits for the row, held joystick",
        check_long_question_focus(simulator, directory, true));

    step = settle_detail(simulator, SV_SIM_SCENARIO_WORKING);
    step = step && publish_waiting_question(simulator, 2601U, SV_HOST_TASK_INPUT, "Which one?");
    ok &= waiting_focus_report("question that replaces Working in place",
        step && waiting_first_row_focused(simulator, true));

    step = settle_detail(simulator, SV_SIM_SCENARIO_WAITING) &&
        publish_waiting_question(simulator, 2701U, SV_HOST_TASK_APPROVE, "rm -rf build");
    step = step && waiting_first_row_focused(simulator, false) &&
        !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) &&
        !state->waiting_submission.pending &&
        capture_frame(simulator, directory, "waiting-approval", 0U) &&
        apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
    pump_at(simulator, simulator->now_ms + 400U);
    ok &= waiting_focus_report("approval needs a move down",
        step && waiting_first_row_focused(simulator, true));
    return ok;
}

static bool host_focus_report(const char *name, bool ok)
{
    printf("HOST_FOCUS %-44s %s\n", name, ok ? "PASS" : "FAIL");
    return ok;
}

static const sv_dashboard_lvgl_host_focus_t *host_focus_of(const simulator_t *simulator)
{
    return &simulator->renderer->detail.host_focus;
}

static bool host_focus_object_is_hidden(const lv_obj_t *object)
{
    return lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static bool host_focus_capture_at(simulator_t *simulator, const char *directory,
                                  const char *name, uint32_t start_ms, uint32_t offset_ms)
{
    pump_at(simulator, start_ms + offset_ms);
    return capture_frame(simulator, directory, name, offset_ms);
}

/* Right, then the simulated Mac confirmation. Returns the confirm time. */
static bool host_focus_enter(simulator_t *simulator, uint32_t *out_confirm_ms)
{
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT)) return false;
    request_host_session(simulator);
    if(!simulator->host_takeover_pending) return false;
    pump_at(simulator, simulator->now_ms + SIM_HOST_TAKEOVER_MS);
    update_host_takeover(simulator);
    *out_confirm_ms = simulator->now_ms;
    return host_session_active(simulator);
}

static bool host_focus_settled_hidden(simulator_t *simulator)
{
    const sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    return !host_session_active(simulator) &&
           !sv_dashboard_lvgl_host_focus_is_visible(host_focus_of(simulator)) &&
           !host_focus_object_is_hidden(detail->scrollbar.root) &&
           simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL;
}

static bool host_focus_exit_case(simulator_t *simulator, const char *directory,
                                 const char *name, char key)
{
    uint32_t t0 = 0U;
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WAITING) ||
       !host_focus_enter(simulator, &t0)) return false;
    pump_at(simulator, t0 + SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS + 40U);
    const uint64_t task_id = simulator->scenario.state.detail_task_id;
    if(key == 'L') {
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return false;
    } else if(key == 'K') {
        if(!plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4) ||
           host_session_active(simulator) ||
           !sv_dashboard_lvgl_plugin_switcher_flow_is_open(&simulator->plugin_switcher.flow) ||
           !plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3)) {
            return false;
        }
    } else {
        set_host_session(simulator, false);
    }
    const uint32_t start = simulator->now_ms;
    char frame[64];
    snprintf(frame, sizeof(frame), "host-exit-%s", name);
    if(!host_focus_capture_at(simulator, directory, frame, start, 0U) ||
       !host_focus_capture_at(simulator, directory, frame, start,
                              SV_DASHBOARD_MOTION_HOST_FOCUS_EXIT_MS / 2U) ||
       !host_focus_capture_at(simulator, directory, frame, start,
                              SV_DASHBOARD_MOTION_HOST_FOCUS_EXIT_MS)) return false;
    return host_focus_settled_hidden(simulator) &&
           simulator->scenario.state.detail_task_id == task_id;
}

static bool host_focus_waiting_undimmed(const sv_dashboard_lvgl_detail_page_t *detail)
{
    lv_obj_update_layout(detail->root);
    return detail->waiting_header_fixed &&
           lv_obj_get_width(detail->waiting_option_container[0]) ==
               SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W &&
           lv_color_eq(lv_obj_get_style_text_color(detail->waiting_question, 0),
                       lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT)) &&
           lv_color_eq(lv_obj_get_style_bg_color(detail->waiting_option_container[0], 0),
                       lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW));
}

static bool host_focus_direct_exit(simulator_t *simulator, bool remove_tasks)
{
    /* Reach a multi-select Waiting page so its retained checkbox styles are exercised. */
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WAITING) ||
       !select_waiting_option(simulator, 0U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE)) {
        return false;
    }
    pump_at(simulator, simulator->now_ms + 800U);
    uint32_t confirm = 0U;
    if(!host_focus_enter(simulator, &confirm)) {
        return false;
    }
    pump_at(simulator, confirm + SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS + 40U);
    const sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    const sv_dashboard_lvgl_host_focus_t *focus = &detail->host_focus;
    if(focus->phase != SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN ||
       !detail->waiting_has_done || detail->host_dim_q16 != UINT16_MAX) {
        return false;
    }

    sv_dashboard_state_t *state = &simulator->scenario.state;
    sv_dashboard_action_t leave = remove_tasks ? sv_dashboard_action_snapshot(NULL) :
        sv_dashboard_action_set_page(SV_DASHBOARD_CORE_PAGE_LIST);
    if(!sv_dashboard_reduce(state, &leave) || state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
       !sv_dashboard_core_present(state, &simulator->scenario.render_state)) {
        return false;
    }
    render_scenario(simulator);
    /* The ungrouped overlay must disappear on the first frame of the return. */
    if(detail->host_session_active || detail->host_dim_q16 || focus->frame.selected ||
       focus->phase != SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN ||
       !host_focus_object_is_hidden(focus->lines) || !host_focus_object_is_hidden(focus->mask) ||
       !host_focus_object_is_hidden(focus->lens) ||
       host_focus_object_is_hidden(detail->scrollbar.root) ||
       !lv_color_eq(lv_obj_get_style_border_color(detail->waiting_option_checkbox[0], 0),
                    lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY))) {
        return false;
    }
    /* Replace just the model, retaining the same LVGL objects across both visits. */
    const sv_sim_scenario_kind_t visits[] = {SV_SIM_SCENARIO_WORKING, SV_SIM_SCENARIO_WAITING};
    for(size_t i = 0U; i < sizeof(visits) / sizeof(visits[0]); ++i) {
        pump_at(simulator, simulator->now_ms + SV_DASHBOARD_MOTION_DETAIL_EXIT_MS);
        sv_sim_scenario_reset(&simulator->scenario, visits[i]);
        simulator->has_rendered_revision = false;
        render_scenario(simulator);
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL) ||
           !host_focus_settled_hidden(simulator)) {
            return false;
        }
        pump_at(simulator, simulator->now_ms + SV_DASHBOARD_MOTION_DETAIL_ENTER_MS);
        if(i == 0U && !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) {
            return false;
        }
    }
    return host_focus_waiting_undimmed(detail);
}

/* The Mac answers the question and animations stop before the hint has left,
 * as on display wake. The next Waiting page must not stay dimmed. */
static bool host_focus_answered_then_stopped(simulator_t *simulator)
{
    uint32_t confirm = 0U;
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WAITING) ||
       !host_focus_enter(simulator, &confirm)) {
        return false;
    }
    pump_at(simulator, confirm + SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS + 40U);
    const sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    if(detail->host_dim_q16 != UINT16_MAX) return false;

    const sv_dashboard_state_t *state = &simulator->scenario.state;
    static sv_app_workspace_t workspace;
    workspace = state->workspace;
    sv_host_task_t *task = &workspace.tasks[sv_dashboard_state_detail_index(state)];
    const sv_host_task_t question = *task;
    memset(&task->waiting, 0, sizeof(task->waiting));
    task->state = SV_HOST_TASK_RUN;
    if(!publish_waiting_refresh(simulator, &workspace) || host_session_active(simulator)) {
        return false;
    }
    sv_dashboard_lvgl_stop_animations(simulator->renderer);
    if(detail->waiting_header_fixed || detail->host_dim_q16) return false;
    *task = question;
    if(!publish_waiting_refresh(simulator, &workspace)) return false;
    for(unsigned i = 0U; i < 10U; ++i) pump_at(simulator, simulator->now_ms + 100U);
    return host_focus_waiting_undimmed(detail);
}

static bool run_host_focus_capture(simulator_t *simulator, const char *directory)
{
    if(simulator == NULL || directory == NULL ||
       !sv_sim_capture_prepare_directory(directory) ||
       !settle_detail(simulator, SV_SIM_SCENARIO_WAITING) ||
       !select_waiting_option(simulator, 3U)) return false;
    pump_at(simulator, simulator->now_ms + 400U);
    bool ok = true;
    sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    const sv_dashboard_lvgl_host_focus_t *focus = host_focus_of(simulator);
    ok &= capture_frame(simulator, directory, "host-01-before", 0);

    /* 1. Nothing changes until the Mac confirms the takeover. */
    ok &= apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT);
    request_host_session(simulator);
    pump_at(simulator, simulator->now_ms + SIM_HOST_TAKEOVER_MS - 50U);
    update_host_takeover(simulator);
    ok &= host_focus_report("1 no hint before Mac confirms",
        !host_session_active(simulator) && !sv_dashboard_lvgl_host_focus_is_visible(focus) &&
        capture_frame(simulator, directory, "host-02-right-unconfirmed", 0));
    pump_at(simulator, simulator->now_ms + 50U);
    update_host_takeover(simulator);
    const uint32_t t0 = simulator->now_ms;

    /* 2. Enter order: shrink to the frame row, grow left, outline fades in. */
    bool order = host_session_active(simulator);
    const int32_t thumb_x = focus->origin.x;
    const bool reduced = simulator->renderer->config.reduced_motion;
    if(reduced) {
        /* Reduced motion shows the settled hint at once. */
        pump_at(simulator, t0);
        order &= focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN && focus->frame.selected &&
                 capture_frame(simulator, directory, "host-03-enter-reduced", 0);
        ok &= host_focus_report("2 enter (reduced motion: no animation)", order);
    } else {
        pump_at(simulator, t0 + 80U);
        order &= capture_frame(simulator, directory, "host-03-enter", 80U);
        order &= !host_focus_object_is_hidden(focus->morph) &&
                 lv_obj_get_width(focus->morph) == focus->origin.width &&
                 host_focus_object_is_hidden(focus->lines) && !focus->frame.selected;
        pump_at(simulator, t0 + 162U);
        order &= capture_frame(simulator, directory, "host-03-enter", 162U);
        order &= lv_obj_get_x(focus->morph) <= thumb_x + 1 &&
                 lv_obj_get_y(focus->morph) == focus->frame_y;
        pump_at(simulator, t0 + 260U);
        order &= capture_frame(simulator, directory, "host-03-enter", 260U);
        order &= lv_obj_get_width(focus->morph) > focus->origin.width &&
                 !host_focus_object_is_hidden(focus->lines) && focus->dim_q16 > 0U;
        pump_at(simulator, t0 + SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS);
        order &= capture_frame(simulator, directory, "host-03-enter",
                               SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS);
        order &= focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN &&
                 focus->frame.selected && host_focus_object_is_hidden(focus->morph) &&
                 host_focus_object_is_hidden(detail->scrollbar.root) &&
                 focus->dim_q16 == 65535U;
        char label[64];
        snprintf(label, sizeof(label), "2 enter order and %u ms",
                 (unsigned)SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS);
        ok &= host_focus_report(label, order);
    }

    /* 3. Geometry and Waiting color. */
    lv_obj_update_layout(detail->root);
    ok &= host_focus_report("3 frame size at right edge, Waiting yellow, status dims",
        lv_obj_get_width(focus->frame.root) == SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_W &&
        lv_obj_get_height(focus->frame.root) == SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_H &&
        lv_obj_get_x(focus->frame.root) == SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_X &&
        lv_color_eq(focus->color, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WAITING)) &&
        lv_obj_get_width(detail->waiting_option_container[0]) ==
            SV_DASHBOARD_LVGL_HOST_FOCUS_ROW_W &&
        strstr(detail->waiting_hint, "Speak into ") == detail->waiting_hint &&
        detail->working_section_header.title_roll.current != NULL &&
        !lv_color_eq(lv_obj_get_style_text_color(
                         detail->working_section_header.title_roll.current, 0),
                     detail->working_section_header.title_roll.current_color) &&
        capture_frame(simulator, directory, "host-04-shown", 0));

    /* 4. The joystick moves the frame on the Screen only. */
    const int32_t bottom_y = lv_obj_get_y(focus->frame.root);
    const int32_t track_before = lv_obj_get_y(detail->track);
    /* About 0.1 s of hold at the slide speed. */
    const int32_t step_px = 26;
    bool moved = move_host_focus(simulator, -3 * step_px);
    pump_at(simulator, simulator->now_ms + 40U);
    moved &= lv_obj_get_y(focus->frame.root) < bottom_y &&
             lv_obj_get_y(detail->track) == track_before &&
             capture_frame(simulator, directory, "host-05-up3", 0);
    moved &= move_host_focus(simulator, step_px);
    pump_at(simulator, simulator->now_ms + 40U);
    moved &= capture_frame(simulator, directory, "host-06-down1", 0);
    const sv_detail_interaction_t *interaction =
        &simulator->scenario.state.detail_interaction;
    moved &= move_host_focus(simulator, -(int32_t)interaction->host_focus_y);
    pump_at(simulator, simulator->now_ms + 40U);
    moved &= lv_obj_get_y(focus->frame.root) == SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TOP_Y &&
             focus->lines_offset == 0 &&
             capture_frame(simulator, directory, "host-07-top", 0);
    /* Past the top, Up scrolls the outline down instead. */
    moved &= move_host_focus(simulator, -2 * step_px);
    pump_at(simulator, simulator->now_ms + 40U);
    moved &= lv_obj_get_y(focus->frame.root) == SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TOP_Y &&
             focus->lines_offset == 2 * step_px &&
             lv_obj_get_y(lv_obj_get_child(focus->lines, 0)) == 2 * step_px &&
             lv_obj_get_y(lv_obj_get_child(focus->lens_lines, 0)) == 2 * step_px &&
             /* The last outline line (y 366) wraps to the top. */
             lv_obj_get_y(lv_obj_get_child(focus->lines, -1)) ==
                 (366 + 2 * step_px) % SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_PERIOD &&
             lv_obj_get_y(detail->track) == track_before &&
             capture_frame(simulator, directory, "host-07-top-scroll", 0);
    /* Down moves the frame back to the bottom, then scrolls to the latest. */
    moved &= move_host_focus(simulator, step_px);
    pump_at(simulator, simulator->now_ms + 40U);
    moved &= lv_obj_get_y(focus->frame.root) ==
                 SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TOP_Y + step_px &&
             focus->lines_offset == 2 * step_px;
    moved &= move_host_focus(simulator, SV_DETAIL_HOST_FOCUS_TRAVEL_PX + 4 * step_px);
    pump_at(simulator, simulator->now_ms + 40U);
    moved &= lv_obj_get_y(focus->frame.root) == bottom_y && focus->lines_offset == 0 &&
             !move_host_focus(simulator, 1);
    ok &= host_focus_report("4 joystick moves frame, scrolls outline past the top, "
                            "page does not scroll", moved);

    /* 5. Recording does not end the session. */
    bool recording = sv_sim_scenario_set_voice_phase(&simulator->scenario,
                                                     SV_HOST_VOICE_RECORDING);
    simulator->has_rendered_revision = false;
    pump_at(simulator, simulator->now_ms + 300U);
    recording &= host_session_active(simulator) &&
                 focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN &&
                 capture_frame(simulator, directory, "host-08-recording", 0);
    (void)sv_sim_scenario_set_voice_phase(&simulator->scenario, SV_HOST_VOICE_NONE);
    simulator->has_rendered_revision = false;
    pump_at(simulator, simulator->now_ms + 300U);
    ok &= host_focus_report("5 recording keeps the session", recording);

    /* 6-9. Every exit returns to the same Detail. */
    char exit_label[64];
    snprintf(exit_label, sizeof(exit_label), "6 Left exits in %u ms",
             (unsigned)SV_DASHBOARD_MOTION_HOST_FOCUS_EXIT_MS);
    ok &= host_focus_report(exit_label,
                            host_focus_exit_case(simulator, directory, "left", 'L'));
    ok &= host_focus_report("7 KEY4 exits",
                            host_focus_exit_case(simulator, directory, "key4", 'K'));
    ok &= host_focus_report("8 question changed/answered on Mac exits",
                            host_focus_exit_case(simulator, directory, "answered", 'C'));
    ok &= host_focus_report("9 disconnect exits",
                            host_focus_exit_case(simulator, directory, "disconnect", 'N'));

    /* 10-15. Colors follow the session state; Left returns to the same Detail. */
    static const struct {
        sv_sim_scenario_kind_t kind;
        const char *name;
        uint32_t rgb;
    } states[] = {
        {SV_SIM_SCENARIO_WORKING, "working", SV_DASHBOARD_LVGL_COLOR_WORKING},
        {SV_SIM_SCENARIO_DONE, "ready", SV_DASHBOARD_LVGL_COLOR_DONE},
        {SV_SIM_SCENARIO_IDLE, "idle", SV_DASHBOARD_LVGL_COLOR_HOST_FOCUS_IDLE},
    };
    for(size_t i = 0U; i < sizeof(states) / sizeof(states[0]); ++i) {
        uint32_t confirm = 0U;
        char frame[64];
        char label[64];
        snprintf(frame, sizeof(frame), "host-09-color-%s", states[i].name);
        snprintf(label, sizeof(label), "%u %s color", (unsigned)(10U + 2U * i), states[i].name);
        bool color = settle_detail(simulator, states[i].kind);
        /* The Mac marks which sessions it can open; fixtures omit it. */
        uint8_t index = sv_dashboard_state_detail_index(&simulator->scenario.state);
        color &= index < simulator->scenario.state.workspace.count;
        if(color) {
            simulator->scenario.state.workspace.tasks[index].waiting.can_open_host_session = true;
        }
        color = color && host_focus_enter(simulator, &confirm);
        pump_at(simulator, confirm + SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS + 40U);
        /* The status word keeps its color outside Waiting. */
        const sv_dashboard_lvgl_text_roll_t *title =
            &detail->working_section_header.title_roll;
        color &= lv_color_eq(focus->color, lv_color_hex(states[i].rgb)) &&
                 title->current != NULL &&
                 lv_color_eq(lv_obj_get_style_text_color(title->current, 0),
                             title->current_color) &&
                 capture_frame(simulator, directory, frame, 0);
        ok &= host_focus_report(label, color);
        const uint64_t task_id = simulator->scenario.state.detail_task_id;
        bool back = apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
        pump_at(simulator, simulator->now_ms + SV_DASHBOARD_MOTION_HOST_FOCUS_EXIT_MS + 40U);
        snprintf(frame, sizeof(frame), "host-10-left-%s", states[i].name);
        snprintf(label, sizeof(label), "%u Left from %s keeps the Detail",
                 (unsigned)(11U + 2U * i), states[i].name);
        back &= host_focus_settled_hidden(simulator) &&
                simulator->scenario.state.detail_task_id == task_id &&
                capture_frame(simulator, directory, frame, 0);
        ok &= host_focus_report(label, back);
    }
    ok &= host_focus_report("16 Agent Monitor clears the overlay and Waiting dim",
                            host_focus_direct_exit(simulator, false));
    ok &= host_focus_report("17 lost workspace clears the overlay and Waiting dim",
                            host_focus_direct_exit(simulator, true));
    ok &= host_focus_report("18 answer then stop leaves no Waiting dim",
                            host_focus_answered_then_stopped(simulator));
    printf("HOST_FOCUS overall %s\n", ok ? "PASS" : "FAIL");
    return ok;
}

/* Copy capture: platform-neutral Screen copy and the Waiting hints that name the host
 * platform. Text widths are measured with the label's own font and spacing. */
static int32_t copy_text_width(lv_obj_t *label, const char *text)
{
    lv_point_t size;
    lv_text_get_size(&size, text, lv_obj_get_style_text_font(label, 0),
                     lv_obj_get_style_text_letter_space(label, 0),
                     lv_obj_get_style_text_line_space(label, 0), LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

static bool copy_label_fits(lv_obj_t *label)
{
    lv_obj_update_layout(label);
    const int32_t text_width = copy_text_width(label, lv_label_get_text(label));
    const int32_t content_width = lv_obj_get_content_width(label);
    printf("COPY \"%s\" text_w=%d content_w=%d\n", lv_label_get_text(label), (int)text_width,
           (int)content_width);
    return text_width <= content_width;
}

/* Publish a task edit for the copy checks and let the Detail settle. */
static bool copy_publish_waiting(simulator_t *simulator, void (*edit)(sv_host_task_t *task))
{
    sv_dashboard_state_t *state = &simulator->scenario.state;
    uint8_t index = sv_dashboard_state_detail_index(state);
    if(index >= state->workspace.count) return false;
    sv_app_workspace_t workspace = state->workspace;
    ++workspace.sequence;
    ++workspace.last_update_ms;
    sv_host_task_t *task = &workspace.tasks[index];
    task->sequence = workspace.sequence;
    edit(task);
    sv_dashboard_action_t snapshot = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(state, &snapshot) ||
       !sv_dashboard_core_present(state, &simulator->scenario.render_state)) return false;
    simulator->has_rendered_revision = false;
    for(unsigned step = 0; step < 20U; ++step) pump_at(simulator, simulator->now_ms + 40U);
    return true;
}

static void copy_clear_task_text(sv_host_task_t *task)
{
    task->progress_text[0] = '\0';
    task->reply_text[0] = '\0';
    task->prompt_text[0] = '\0';
}

static bool copy_check_placeholder(simulator_t *simulator, const char *directory,
                                   sv_sim_scenario_kind_t kind, const char *name,
                                   const char *expected)
{
    if(!settle_detail(simulator, kind) ||
       !copy_publish_waiting(simulator, copy_clear_task_text)) return false;
    sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    char rendered[256] = {0};
    if(detail->markdown_body != NULL &&
       !lv_obj_has_flag(sv_md_view_object(detail->markdown_body), LV_OBJ_FLAG_HIDDEN)) {
        snprintf(rendered, sizeof(rendered), "%s", detail->body_text);
    } else {
        snprintf(rendered, sizeof(rendered), "%s", lv_label_get_text(detail->body));
    }
    bool ok = strstr(rendered, expected) != NULL && strstr(rendered, "Mac") == NULL;
    printf("COPY %-12s body=\"%s\" %s\n", name, rendered, ok ? "PASS" : "FAIL");
    return capture_frame(simulator, directory, name, 0) && ok;
}

static void copy_mark_completing(sv_host_task_t *task)
{
    task->waiting.completing_on_mac = true;
}

static void copy_make_open_question(sv_host_task_t *task)
{
    task->state = SV_HOST_TASK_APPROVE;
    task->waiting = (sv_host_waiting_t) {
        .has_waiting = true,
        .can_open_host_session = true,
        .waiting_id = 2501U,
        .question_type = 4,
        .right_action = 4,
        .question = "Review the plan in its original session before continuing.",
    };
}

static bool copy_check_hint(simulator_t *simulator, const char *directory,
                            const char *name, const char *expected)
{
    sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    lv_obj_t *meta = detail->working_section_header.meta;
    lv_obj_update_layout(meta);
    const int32_t text_width = copy_text_width(meta, lv_label_get_text(meta));
    const int32_t content_width = lv_obj_get_content_width(meta);
    bool ok = strcmp(lv_label_get_text(meta), expected) == 0 && text_width <= content_width;
    printf("COPY %-26s \"%s\" text_w=%d content_w=%d %s\n", name, lv_label_get_text(meta),
           (int)text_width, (int)content_width, ok ? "PASS" : "FAIL");
    return capture_frame(simulator, directory, name, 0) && ok;
}

static bool run_platform_copy_capture(simulator_t *simulator, const char *directory)
{
    static const struct {
        sv_app_host_platform_t platform;
        const char *computer;
        const char *name;
    } platforms[] = {
        {SV_APP_HOST_PLATFORM_MAC, "Mac", "mac"},
        {SV_APP_HOST_PLATFORM_WINDOWS, "Windows", "windows"},
    };
    bool ok = true;
    for(size_t i = 0U; i < sizeof(platforms) / sizeof(platforms[0]); ++i) {
        const char *computer = platforms[i].computer;
        const char *platform_name = platforms[i].name;
        char expected[64];
        char name[64];
        ok &= settle_detail(simulator, SV_SIM_SCENARIO_WAITING);
        (void)sv_dashboard_state_set_host_platform(&simulator->scenario.state,
                                                   platforms[i].platform);
        publish_interaction(simulator);
        pump_at(simulator, simulator->now_ms + 400U);
        simulator->scenario.state.detail_interaction.submission_unconfirmed = true;
        publish_interaction(simulator);
        pump_at(simulator, simulator->now_ms + 400U);
        snprintf(expected, sizeof(expected), "Check on %s", computer);
        snprintf(name, sizeof(name), "platform-%s-check", platform_name);
        ok &= copy_check_hint(simulator, directory, name, expected);

        ok &= copy_publish_waiting(simulator, copy_mark_completing);
        snprintf(expected, sizeof(expected), "Completing on %s", computer);
        snprintf(name, sizeof(name), "platform-%s-completing", platform_name);
        ok &= copy_check_hint(simulator, directory, name, expected);

        ok &= copy_publish_waiting(simulator, copy_make_open_question);
        sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
        lv_obj_t *title_label = detail->current_step;
        snprintf(expected, sizeof(expected), "Open on %s", computer);
        bool title = strcmp(lv_label_get_text(title_label), expected) == 0;
        lv_obj_update_layout(title_label);
        const int32_t text_width = copy_text_width(title_label, expected);
        const int32_t content_width = lv_obj_get_content_width(title_label);
        title &= text_width <= content_width;
        snprintf(name, sizeof(name), "platform-%s-open-title", platform_name);
        printf("COPY %-26s \"%s\" text_w=%d content_w=%d %s\n", name,
               lv_label_get_text(title_label), (int)text_width, (int)content_width,
               title ? "PASS" : "FAIL");
        ok &= capture_frame(simulator, directory, name, 0) && title;
        snprintf(expected, sizeof(expected), "Right to open on %s", computer);
        snprintf(name, sizeof(name), "platform-%s-right-to-open", platform_name);
        ok &= copy_check_hint(simulator, directory, name, expected);

        /* The Host focus hint names the session's app, not the platform. */
        ok &= settle_detail(simulator, SV_SIM_SCENARIO_WAITING);
        (void)sv_dashboard_state_set_host_platform(&simulator->scenario.state,
                                                   platforms[i].platform);
        uint32_t confirm = 0U;
        ok &= host_focus_enter(simulator, &confirm);
        pump_at(simulator, confirm + SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS + 40U);
        snprintf(name, sizeof(name), "platform-%s-speak-into", platform_name);
        ok &= copy_check_hint(simulator, directory, name,
                              "Speak into Codex CLI · Left to return");
    }
    return ok;
}

static bool run_copy_capture(simulator_t *simulator, const char *directory)
{
    if(simulator == NULL || directory == NULL ||
       !sv_sim_capture_prepare_directory(directory)) return false;
    reset_simulator(simulator, SV_SIM_SCENARIO_EMPTY);
    pump_at(simulator, simulator->now_ms + 1200U);
    sv_app_workspace_t workspace = simulator->scenario.state.workspace;
    workspace.connection = SV_APP_CONNECTION_DISCONNECTED;
    ++workspace.sequence;
    sv_dashboard_action_t disconnected = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(&simulator->scenario.state, &disconnected) ||
       !sv_dashboard_core_present(&simulator->scenario.state,
                                  &simulator->scenario.render_state)) return false;
    simulator->has_rendered_revision = false;
    pump_at(simulator, simulator->now_ms + 400U);
    lv_obj_t *empty = simulator->renderer->mission_board.empty_label;
    bool ok = !lv_obj_has_flag(empty, LV_OBJ_FLAG_HIDDEN) &&
              strcmp(lv_label_get_text(empty), "Open SlashVibe on your computer") == 0 &&
              copy_label_fits(empty);
    printf("COPY %-12s text=\"%s\" hidden=%d %s\n", "disconnected", lv_label_get_text(empty),
           lv_obj_has_flag(empty, LV_OBJ_FLAG_HIDDEN), ok ? "PASS" : "FAIL");
    ok &= capture_frame(simulator, directory, "copy-disconnected", 0);
    ok &= copy_check_placeholder(simulator, directory, SV_SIM_SCENARIO_IDLE,
                                 "copy-live-placeholder",
                                 "Live task details are projected by SlashVibe.");
    ok &= copy_check_placeholder(simulator, directory, SV_SIM_SCENARIO_UNKNOWN,
                                 "copy-unknown-placeholder",
                                 "SlashVibe has not provided a reliable state for this task.");
    ok &= run_platform_copy_capture(simulator, directory);
    printf("COPY overall %s\n", ok ? "PASS" : "FAIL");
    return ok;
}

static bool run_waiting_flow_capture(simulator_t *simulator,
                                     const char *directory)
{
    if(simulator == NULL || directory == NULL ||
       !sv_sim_capture_prepare_directory(directory) ||
       !check_waiting_first_focus(simulator, directory) ||
       !settle_detail(simulator, SV_SIM_SCENARIO_WAITING)) return false;

    sv_dashboard_state_t *state = &simulator->scenario.state;
    sv_detail_interaction_t *view = &state->detail_interaction;
    sv_dashboard_lvgl_detail_page_t *detail = &simulator->renderer->detail;
    if(view->has_done || !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT) ||
       state->detail_intent.kind != SV_DASHBOARD_DETAIL_INTENT_OPEN_HOST_SESSION ||
       state->detail_intent.waiting_id != 2101U || state->detail_intent.choices != 0U ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK) ||
       state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
    pump_at(simulator, simulator->now_ms + 800U);

    if(!select_waiting_option(simulator, 1U) ||
       strcmp(detail->waiting_hint, "Turn to pick · Press to confirm") ||
       strcmp(lv_label_get_text(detail->waiting_option_key[1]), "B") ||
       lv_obj_has_flag(detail->waiting_option_key[1], LV_OBJ_FLAG_HIDDEN) ||
       !capture_frame(simulator, directory, "waiting-single", 0) ||
       !select_waiting_option(simulator, 3U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       view->checked_options != 0x08U || state->detail_intent.kind != SV_DASHBOARD_DETAIL_INTENT_NONE ||
       !select_waiting_option(simulator, 1U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       simulator->scenario.waiting_drafts[SV_SIM_WAITING_QUESTION_MORNING].choices != 0x02U ||
       !capture_waiting_question_transition(simulator, directory, "waiting-forward", 2101U, 2201U, 1)) {
        return false;
    }

    if(strcmp(lv_label_get_text(detail->waiting_progress), "2/3") ||
       sv_detail_waiting_row_count(view) != 8U || !view->has_done ||
       !select_waiting_option(simulator, 7U) ||
       apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       state->waiting_submission.pending || strcmp(detail->waiting_hint, "Check an option first") ||
       !capture_frame(simulator, directory, "waiting-empty-done", 0)) return false;

    if(!select_waiting_option(simulator, 0U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       view->checked_options != 0x01U || state->detail_intent.kind != SV_DASHBOARD_DETAIL_INTENT_NONE ||
       !select_waiting_option(simulator, 2U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       view->checked_options != 0x05U ||
       !capture_frame(simulator, directory, "waiting-multiple", 0)) return false;

    /* A host completion snapshot pauses local answers and preserves the draft. */
    sv_app_workspace_t workspace = state->workspace;
    uint8_t task_index = sv_dashboard_state_detail_index(state);
    if(task_index >= workspace.count) return false;
    workspace.tasks[task_index].waiting.completing_on_mac = true;
    if(!publish_waiting_refresh(simulator, &workspace) ||
       strcmp(detail->waiting_hint, "Completing on Mac") ||
       apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       skip_waiting_question(simulator) || view->checked_options != 0x05U ||
       !capture_frame(simulator, directory, "waiting-completing-on-mac", 0)) return false;
    workspace.tasks[task_index].waiting.completing_on_mac = false;
    if(!publish_waiting_refresh(simulator, &workspace) ||
       !select_waiting_option(simulator, 5U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       !select_waiting_option(simulator, 7U) ||
       apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE)) return false;

    /* The codec tests cover the Other payload. Here the mock host supplies the adopted draft. */
    view->adopted_dictation_round = 17U;
    snprintf(view->other_text, sizeof(view->other_text),
             "Write postcards\nVisit the museum\nTake a walk\nGet coffee\nRead a book");
    workspace = state->workspace;
    if(!publish_waiting_refresh(simulator, &workspace) || view->selected_option_index != 7U ||
       view->checked_options != 0x25U || view->adopted_dictation_round != 17U) return false;
    /* Done already has focus when the transcript arrives. Keep it fully visible as the row grows. */
    sv_detail_interaction_bounds_t refreshed;
    if(!sv_dashboard_lvgl_detail_bounds(simulator->renderer, &refreshed)) return false;
    sv_dashboard_action_t sync = sv_dashboard_action_detail_bounds_changed(refreshed);
    if(sv_dashboard_reduce(state, &sync)) {
        if(!sv_dashboard_core_present(state, &simulator->scenario.render_state)) return false;
        render_scenario(simulator);
    }
    pump_at(simulator, simulator->now_ms + 500U);
    lv_obj_update_layout(detail->root);
    lv_area_t viewport, done;
    lv_obj_get_coords(detail->viewport, &viewport);
    lv_obj_get_coords(detail->waiting_done, &done);
    if(done.y1 < viewport.y1 || done.y2 > viewport.y2) {
        fprintf(stderr, "waiting Done y=%d..%d outside viewport %d..%d after dictation\n",
                (int)done.y1, (int)done.y2, (int)viewport.y1, (int)viewport.y2);
        return false;
    }
    if(strcmp(detail->waiting_hint, "Press to send") ||
       lv_obj_get_style_shadow_opa(detail->waiting_done, 0) != LV_OPA_COVER ||
       lv_obj_get_x(detail->waiting_done) + lv_obj_get_width(detail->waiting_done) !=
           SV_SCREEN_VISIBLE_W - 30 ||
       !capture_frame(simulator, directory, "waiting-ready-done", 0) ||
       !select_waiting_option(simulator, 5U) ||
       strcmp(detail->waiting_hint, "Turn to move · Press to check") ||
       lv_obj_get_style_shadow_opa(detail->waiting_done, 0) != LV_OPA_TRANSP ||
       !capture_frame(simulator, directory, "waiting-other", 0) ||
       !select_waiting_option(simulator, 7U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       simulator->scenario.waiting_drafts[SV_SIM_WAITING_QUESTION_AFTERNOON].choices != 0x25U ||
       simulator->scenario.waiting_drafts[SV_SIM_WAITING_QUESTION_AFTERNOON].dictation_round != 17U ||
       !capture_waiting_question_transition(simulator, directory, "waiting-done", 2201U, 2301U, 1)) return false;

    if(view->has_done || !select_waiting_option(simulator, 2U) ||
       strcmp(detail->waiting_hint, "Press to go back") ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE) ||
       !capture_waiting_question_transition(simulator, directory, "waiting-back", 2301U, 2201U, -1) ||
       view->checked_options != 0x25U || view->adopted_dictation_round != 17U ||
       !skip_waiting_question(simulator) ||
       simulator->scenario.waiting_drafts[SV_SIM_WAITING_QUESTION_AFTERNOON].choices != 0U ||
       !capture_waiting_question_transition(simulator, directory, "waiting-skip", 2201U, 2301U, 1) ||
       !select_waiting_option(simulator, 0U) ||
       !apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE)) return false;
    return capture_waiting_completion_transition(simulator, directory, 2301U) &&
           capture_waiting_handoff_prompt(simulator, directory);
}

static bool capture_token_roll_sequence(
    simulator_t *simulator,
    const char *directory,
    const char *sequence,
    uint64_t token_id,
    int64_t primary_milli,
    int64_t secondary_milli,
    uint8_t expected_role,
    uint8_t expected_slots)
{
    static const uint32_t times[] = {0U, 85U, 170U, 190U, 210U, 230U};
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    /* The entrance animation will preempt the indicator micro-animations. The numerical changes will be announced only after the list is ready. */
    const uint32_t intro_start = simulator->now_ms;
    while(!simulator->renderer->mission_board.intro_completed) {
        if(simulator->now_ms - intro_start >= 2000U) {
            fprintf(stderr, "%s: mission board intro did not settle\n", sequence);
            return false;
        }
        pump_at(simulator, simulator->now_ms + 16U);
    }
    const sv_app_metric_t *metric = NULL;
    for(uint8_t index = 0U;
        index < simulator->scenario.state.workspace.metric_count;
        ++index) {
        if(simulator->scenario.state.workspace.metrics[index].token_id ==
           token_id) {
            metric = &simulator->scenario.state.workspace.metrics[index];
            break;
        }
    }
    if(metric == NULL ||
       !sv_sim_scenario_update_metric(
           &simulator->scenario, token_id, primary_milli, secondary_milli,
           metric->health)) return false;
    simulator->has_rendered_revision = false;
    const uint32_t base = simulator->now_ms;
    const uint32_t total_ms = SV_DASHBOARD_MOTION_NUMERIC_ROLL_MS +
        (uint32_t)(expected_slots - 1U) *
            SV_DASHBOARD_MOTION_NUMERIC_STAGGER_MS;
    for(size_t index = 0U; index < sizeof(times) / sizeof(times[0]); ++index) {
        const uint32_t elapsed = times[index];
        pump_at(simulator, base + elapsed);
        sv_dashboard_lvgl_inspection_t inspection;
        if(!inspect_renderer(simulator, &inspection)) return false;
        const bool expected_active = elapsed < total_ms;
        if(inspection.numeric_roll_active != expected_active ||
           (expected_active &&
            (inspection.numeric_roll_token_id != token_id ||
             inspection.numeric_roll_value_role != expected_role ||
             inspection.numeric_roll_changed_slot_count != expected_slots ||
             inspection.numeric_roll_glyph_node_count !=
                 expected_slots * 2U)) ||
           inspection.logical_controller_count >
               SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS ||
           inspection.animated_node_count >
               SV_DASHBOARD_MOTION_MAX_ANIMATED_NODES) {
            fprintf(stderr,
                    "%s t=%u active=%u/%u token=%" PRIu64
                    " role=%u slots=%u nodes=%u\n",
                    sequence, (unsigned)elapsed,
                    inspection.numeric_roll_active, expected_active,
                    inspection.numeric_roll_token_id,
                    inspection.numeric_roll_value_role,
                    inspection.numeric_roll_changed_slot_count,
                    inspection.numeric_roll_glyph_node_count);
            return false;
        }
        if(!capture_frame(simulator, directory, sequence, elapsed)) return false;
    }
    return true;
}

static bool run_token_roll_capture(simulator_t *simulator,
                                   const char *directory)
{
    return simulator != NULL && directory != NULL &&
        sv_sim_capture_prepare_directory(directory) &&
        capture_token_roll_sequence(
            simulator, directory, "token-api", 101U, 391700, 71600,
            0U, 4U) &&
        capture_token_roll_sequence(
            simulator, directory, "token-5h", 102U, 67000, 9000,
            0U, 2U) &&
        capture_token_roll_sequence(
            simulator, directory, "token-7d", 102U, 55000, 12000,
            1U, 2U);
}

static bool run_detail_top_boundary_capture_suite(simulator_t *simulator,
                                      const char *directory,
                                      sv_sim_scenario_kind_t kind,
                                      const char *prefix)
{
    if(!settle_detail(simulator, kind)) return false;
    (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
    pump_at(simulator, simulator->now_ms + 220U);
    const sv_detail_interaction_t *interaction = &simulator->scenario.state.detail_interaction;
    if(interaction->page != SV_DETAIL_PAGE_MAIN || interaction->document_has_history ||
       interaction->document_scroll_y != 0 ||
       !lv_obj_has_flag(simulator->renderer->detail.history_content, LV_OBJ_FLAG_HIDDEN)) return false;
    char name[64];
    int length = snprintf(name, sizeof(name), "%s-detail-top", prefix);
    return length > 0 && (size_t)length < sizeof(name) &&
        capture_frame(simulator, directory, name, 220U);
}

static bool run_working_scroll_header_capture_suite(
    simulator_t *simulator,
    const char *directory)
{
    if(!settle_detail(simulator, SV_SIM_SCENARIO_WORKING)) return false;
    sv_dashboard_lvgl_inspection_t inspection;
    if(!inspect_renderer(simulator, &inspection)) return false;
    int32_t header_y = inspection.detail_header_title.y;
    int32_t scrollbar_y = inspection.detail_scrollbar.y;
    int32_t section_y = inspection.detail_scroll_section_header.y;
    int32_t section_meta_y = inspection.detail_scroll_section_meta.y;
    int32_t track_y = inspection.detail_track_y;
    if(!capture_frame(simulator, directory, "working-scroll-top", 220U)) {
        return false;
    }
    if(!apply_detail_scroll_delta(simulator, 96)) return false;
    uint32_t scroll_base = simulator->now_ms;
    pump_at(simulator, scroll_base + 90U);
    if(!inspect_renderer(simulator, &inspection) ||
       inspection.detail_header_title.y != header_y ||
       inspection.detail_scrollbar.y != scrollbar_y ||
       inspection.detail_scroll_section_header.y - section_y !=
           inspection.detail_track_y - track_y ||
       inspection.detail_scroll_section_meta.y - section_meta_y !=
           inspection.detail_track_y - track_y) {
        return false;
    }
    if(!capture_frame(simulator, directory, "working-scroll-middle", 90U)) {
        return false;
    }
    pump_at(simulator, scroll_base + 220U);
    return capture_frame(simulator, directory, "working-scroll-end", 220U);
}

static bool run_list_voice_capture_suite(simulator_t *simulator, const char *directory)
{
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 220);
    if(!capture_frame(simulator, directory, "list-before-recording", 0)) return false;
    if(!sv_sim_scenario_set_voice_phase(&simulator->scenario, SV_HOST_VOICE_RECORDING)) return false;
    render_scenario(simulator);
    uint32_t started = simulator->now_ms;
    static const uint32_t times[] = {0, 212, 800, 1600};
    for(unsigned i = 0; i < sizeof(times) / sizeof(times[0]); ++i) {
        pump_at(simulator, started + times[i]);
        if(!capture_frame(simulator, directory, "list-recording-start", times[i])) return false;
    }
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
    pump_at(simulator, simulator->now_ms + 220);
    if(!capture_frame(simulator, directory, "list-recording-enter-detail", 0)) return false;
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return false;
    pump_at(simulator, simulator->now_ms + 220);
    if(!sv_sim_scenario_set_voice_phase(&simulator->scenario, SV_HOST_VOICE_NONE)) return false;
    render_scenario(simulator);
    pump_at(simulator, simulator->now_ms + 220);
    if(!capture_frame(simulator, directory, "list-recording-stopped", 0)) return false;
    reset_simulator(simulator, SV_SIM_SCENARIO_EMPTY);
    if(!sv_sim_scenario_set_voice_phase(&simulator->scenario, SV_HOST_VOICE_RECORDING)) return false;
    render_scenario(simulator);
    pump_at(simulator, simulator->now_ms + 1650);
    return capture_frame(simulator, directory, "empty-list-recording", 0);
}

static bool run_voice_capture_suite(simulator_t *simulator,
                                    const char *directory)
{
    static const struct {
        sv_host_voice_phase_t phase;
        const char *name;
    } phases[] = {
        {SV_HOST_VOICE_RECORDING, "voice-recording"},
        {SV_HOST_VOICE_TRANSCRIBING, "voice-transcribing"},
        {SV_HOST_VOICE_TRANSCRIPT_READY, "voice-transcript-ready"},
        {SV_HOST_VOICE_FAILED, "voice-failed"},
    };
    if(!settle_detail(simulator, SV_SIM_SCENARIO_SPEAKING)) return false;
    if(!sv_sim_scenario_set_voice_phase(&simulator->scenario, SV_HOST_VOICE_NONE)) return false;
    render_scenario(simulator);
    pump_at(simulator, simulator->now_ms + 220U);
    if(!capture_frame(simulator, directory, "beam-before-recording", 0U)) return false;
    for(size_t index = 0U; index < sizeof(phases) / sizeof(phases[0]); ++index) {
        if(!sv_sim_scenario_set_voice_phase(&simulator->scenario,
                                            phases[index].phase)) {
            return false;
        }
        const sv_dashboard_render_state_t *state =
            sv_sim_scenario_render_state(&simulator->scenario);
        if(state == NULL || state->detail_index >= state->workspace.count ||
           !state->workspace.voice_overlay.present ||
           state->workspace.voice_overlay.target_task_id !=
               state->detail_task_id ||
           state->workspace.voice_overlay.phase != phases[index].phase) {
            return false;
        }
        render_scenario(simulator);
        if(index == 0) {
            const uint32_t started = simulator->now_ms;
            static const uint32_t samples[] = {0, 100, 212, 352, 800, 1600};
            for(unsigned i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
                pump_at(simulator, started + samples[i]);
                if(!capture_frame(simulator, directory, "beam-recording-start", samples[i])) return false;
            }
            slashvibe_voice_aurora_runtime_set_audio_level(1.0f);
            pump_at(simulator, started + 2500);
            if(!capture_frame(simulator, directory, "beam-recording-loud", 2500)) return false;
        }
        pump_at(simulator, simulator->now_ms + 220U);
        if(!capture_frame(simulator, directory, phases[index].name, 220U)) {
            return false;
        }
    }
    if(!sv_sim_scenario_set_voice_phase(&simulator->scenario,
                                        SV_HOST_VOICE_NONE)) {
        return false;
    }
    render_scenario(simulator);
    pump_at(simulator, simulator->now_ms + 220U);
    const sv_dashboard_render_state_t *state =
        sv_sim_scenario_render_state(&simulator->scenario);
    sv_dashboard_lvgl_inspection_t inspection;
    return inspect_renderer(simulator, &inspection) &&
           state != NULL && state->detail_index < state->workspace.count &&
           !state->workspace.voice_overlay.present &&
           inspection.detail_surface ==
               SV_DASHBOARD_LVGL_INSPECTION_DETAIL_MAIN &&
           run_list_voice_capture_suite(simulator, directory);
}

static bool capture_fixture(simulator_t *simulator,
                            const char *directory,
                            sv_sim_scenario_kind_t kind)
{
    char sequence[64];
    int length = snprintf(sequence,
                          sizeof(sequence),
                          "fixture-%s",
                          sv_sim_scenario_name(kind));
    if(length <= 0 || (size_t)length >= sizeof(sequence)) return false;
    reset_simulator(simulator, kind);
    pump_at(simulator, simulator->now_ms + 220U);
    return capture_frame(simulator, directory, sequence, 0U);
}

static bool run_boot_capture_suite(simulator_t *simulator,
                                   const char *directory)
{
    static const uint32_t reveal_times[] = {
        0U, 300U, 599U, 600U, 1000U, 1399U, 1400U,
    };
    static const uint32_t exit_times[] = {
        0U, 150U, 299U, 300U, 450U, 599U, 600U,
    };
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    uint32_t base = simulator->now_ms;
    const sv_system_boot_presentation_t presentation = {0};
    if(!sv_system_boot_show(&simulator->boot,
                                    &presentation,
                                    base)) {
        return false;
    }
    for(size_t index = 0U;
        index < sizeof(reveal_times) / sizeof(reveal_times[0]);
        ++index) {
        uint32_t elapsed = reveal_times[index];
        sv_system_boot_step(&simulator->boot, base + elapsed);
        pump_at(simulator, base + elapsed);
        if(!capture_frame(simulator,
                          directory,
                          "boot-wordmark",
                          elapsed)) {
            return false;
        }
    }

    sv_system_boot_request_exit(&simulator->boot, base + 1400U);
    for(size_t index = 0U;
        index < sizeof(exit_times) / sizeof(exit_times[0]);
        ++index) {
        uint32_t elapsed = exit_times[index];
        sv_system_boot_step(&simulator->boot,
                                    base + 1400U + elapsed);
        pump_at(simulator, base + 1400U + elapsed);
        if(!capture_frame(simulator,
                          directory,
                          "boot-handoff",
                          elapsed)) {
            return false;
        }
    }
    return sv_system_boot_is_complete(&simulator->boot);
}

static bool run_ota_capture_suite(simulator_t *simulator,
                                  const char *directory)
{
    static const struct {
        const char *name;
        sv_system_ota_presentation_t presentation;
    } states[] = {
        {
            .name = "ota-receiving-0",
            .presentation = {
                .phase = SV_SYSTEM_OTA_RECEIVING,
                .partition = "ota_1",
                .expected_size = 4U * 1024U * 1024U,
                .written = 0U,
            },
        },
        {
            .name = "ota-receiving-mid",
            .presentation = {
                .phase = SV_SYSTEM_OTA_RECEIVING,
                .partition = "ota_1",
                .expected_size = 4U * 1024U * 1024U,
                .written = 2U * 1024U * 1024U,
            },
        },
        {
            .name = "ota-ready",
            .presentation = {
                .phase = SV_SYSTEM_OTA_READY_TO_RESTART,
                .partition = "ota_1",
                .expected_size = 4U * 1024U * 1024U,
                .written = 4U * 1024U * 1024U,
            },
        },
        {
            .name = "ota-checking-health",
            .presentation = {
                .phase = SV_SYSTEM_OTA_CHECKING_HEALTH,
            },
        },
        {
            .name = "ota-cancelled",
            .presentation = {
                .phase = SV_SYSTEM_OTA_CANCELLED,
                .partition = "ota_1",
                .expected_size = 4U * 1024U * 1024U,
                .written = 2U * 1024U * 1024U,
            },
        },
    };

    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 220U);
    for(size_t index = 0U; index < sizeof(states) / sizeof(states[0]); ++index) {
        if(!sv_system_ota_render(&simulator->ota,
                                         &states[index].presentation)) {
            return false;
        }
        pump_at(simulator, simulator->now_ms + 30U);
        if(!capture_frame(simulator,
                          directory,
                          states[index].name,
                          0U)) {
            return false;
        }
    }
    sv_system_ota_hide(&simulator->ota);
    return true;
}

static bool validate_mission_marker_geometry(simulator_t *simulator)
{
    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 1200U);
    sv_dashboard_lvgl_inspection_t inspection;
    if(!inspect_renderer(simulator, &inspection)) return false;
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_VISIBLE_ROWS;
        ++index) {
        const sv_dashboard_lvgl_rect_t *marker =
            &inspection.row_marker[index];
        int32_t center_x = marker->x + marker->width / 2;
        int32_t center_y = marker->y + marker->height / 2;
        int32_t expected_center_x = SV_DASHBOARD_LVGL_ROW_X +
            SV_DASHBOARD_LVGL_ROW_MARKER_CENTER_X;
        int32_t expected_center_y = SV_DASHBOARD_LVGL_LIST_Y +
            SV_DASHBOARD_LVGL_ROW_Y +
            (int32_t)index * SV_DASHBOARD_LVGL_ROW_STEP +
            SV_DASHBOARD_LVGL_ROW_MARKER_CENTER_Y;
        if(center_x != expected_center_x || center_y != expected_center_y) {
            fprintf(stderr,
                    "marker geometry mismatch at row %u: actual=(%ld,%ld) expected=(%ld,%ld)\n",
                    (unsigned)index,
                    (long)center_x,
                    (long)center_y,
                    (long)expected_center_x,
                    (long)expected_center_y);
            return false;
        }
    }
    return true;
}

static bool validate_mission_agent_icons(simulator_t *simulator)
{
    static const struct {
        sv_host_provider_t provider;
        const lv_image_dsc_t *expected;
    } cases[] = {
        {SV_HOST_PROVIDER_CLAUDE, &sv_agent_icon_claude_code},
        {SV_HOST_PROVIDER_CODEX, &sv_agent_icon_codex},
        {SV_HOST_PROVIDER_CODEX_APP, &sv_agent_icon_codex},
        {SV_HOST_PROVIDER_GEMINI, &sv_agent_icon_gemini_cli},
        {SV_HOST_PROVIDER_CURSOR, &sv_agent_icon_cursor},
        {SLASHVIBE_PROVIDER_ANTIGRAVITY, &sv_agent_icon_antigravity},
        {SLASHVIBE_PROVIDER_CLAUDE, &sv_agent_icon_claude},
        {SLASHVIBE_PROVIDER_CLINE, &sv_agent_icon_cline},
        {SLASHVIBE_PROVIDER_CODEBUDDY, &sv_agent_icon_codebuddy},
        {SLASHVIBE_PROVIDER_DEVIN, &sv_agent_icon_devin},
        {SLASHVIBE_PROVIDER_DSH, &sv_agent_icon_dsh},
        {SLASHVIBE_PROVIDER_GITHUB_COPILOT, &sv_agent_icon_github_copilot},
        {SLASHVIBE_PROVIDER_GROK_BOT, &sv_agent_icon_grok_bot},
        {SLASHVIBE_PROVIDER_HERMES_AGENT, &sv_agent_icon_hermes_agent},
        {SLASHVIBE_PROVIDER_JUNIE, &sv_agent_icon_junie},
        {SLASHVIBE_PROVIDER_KILO_CODE, &sv_agent_icon_kilo_code},
        {SLASHVIBE_PROVIDER_KIMI_CODE, &sv_agent_icon_kimi_code},
        {SLASHVIBE_PROVIDER_KIRO, &sv_agent_icon_kiro},
        {SLASHVIBE_PROVIDER_OPENCLAW, &sv_agent_icon_openclaw},
        {SLASHVIBE_PROVIDER_OPENCODE, &sv_agent_icon_opencode},
        {SLASHVIBE_PROVIDER_OPENHANDS, &sv_agent_icon_openhands},
        {SLASHVIBE_PROVIDER_PI_AGENT, &sv_agent_icon_pi_agent},
        {SLASHVIBE_PROVIDER_QODER, &sv_agent_icon_qoder},
        {SLASHVIBE_PROVIDER_QWEN_CODE, &sv_agent_icon_qwen_code},
        {SLASHVIBE_PROVIDER_ROO_CODE, &sv_agent_icon_roo_code},
        {SLASHVIBE_PROVIDER_TRAE, &sv_agent_icon_trae},
        {SLASHVIBE_PROVIDER_WINDSURF, &sv_agent_icon_windsurf},
        {SLASHVIBE_PROVIDER_GROK_BUILD, &sv_agent_icon_cursor},
        {SV_HOST_PROVIDER_UNKNOWN, NULL},
        {SV_HOST_PROVIDER_CLAUDE, &sv_agent_icon_claude_code},
        {(sv_host_provider_t)29U, NULL},
        {SV_HOST_PROVIDER_CODEX, &sv_agent_icon_codex},
        {(sv_host_provider_t)UINT8_MAX, NULL},
    };

    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    pump_at(simulator, simulator->now_ms + 1200U);
    sv_dashboard_render_state_t *state = &simulator->scenario.render_state;
    sv_host_task_t *task = &state->workspace.tasks[0];
    sv_dashboard_lvgl_task_row_t *row = NULL;
    for (uint8_t index = 0; index < SLASHVIBE_APP_MAX_TASKS; ++index) {
        sv_dashboard_lvgl_task_row_t *candidate = &simulator->renderer->mission_board.rows[index];
        if (candidate->task_id == task->task_id) {
            row = candidate;
            break;
        }
    }
    if (row == NULL || row->agent_logo == NULL) {
        fprintf(stderr, "Mission Board agent icon row is missing\n");
        return false;
    }

    /* Update the icon when a retained task row changes provider, and clear the slot when no mapping exists. */
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        task->provider = cases[index].provider;
        sv_dashboard_lvgl_render(simulator->renderer, state, simulator->now_ms);
        const bool shows_logo = cases[index].expected != NULL;
        if (lv_image_get_src(row->agent_logo) != cases[index].expected ||
            lv_obj_has_flag(row->agent_logo, LV_OBJ_FLAG_HIDDEN) == shows_logo) {
            fprintf(stderr, "Mission Board agent icon mismatch for provider %u\n",
                    (unsigned)task->provider);
            return false;
        }
        sv_dashboard_lvgl_inspection_t inspection;
        if (!shows_logo &&
            (!inspect_renderer(simulator, &inspection) ||
             inspection.row_marker[row->slot_index].width != 0 ||
             inspection.row_marker[row->slot_index].height != 0)) {
            fprintf(stderr, "Mission Board slot not empty for provider %u\n",
                    (unsigned)task->provider);
            return false;
        }
    }
    puts("Mission Board agent icons: provider refresh and empty slot PASS");
    return true;
}

static bool validate_detail_geometry(simulator_t *simulator)
{
    if(!settle_detail(simulator, SV_SIM_SCENARIO_DONE)) return false;
    sv_dashboard_lvgl_inspection_t inspection;
    if(!inspect_renderer(simulator, &inspection)) return false;
    int32_t marker_center_x = inspection.detail_header_marker.x +
                              inspection.detail_header_marker.width / 2;
    int32_t marker_center_y = inspection.detail_header_marker.y +
                              inspection.detail_header_marker.height / 2;
    if(marker_center_x != 32 || marker_center_y != SV_DASHBOARD_LVGL_HEADER_H / 2) {
        fprintf(stderr,
                "detail marker geometry mismatch: (%ld,%ld)\n",
                (long)marker_center_x,
                (long)marker_center_y);
        return false;
    }

    if(!settle_detail(simulator, SV_SIM_SCENARIO_WORKING)) return false;
    if(!inspect_renderer(simulator, &inspection)) return false;
    if(simulator->scenario.state.detail_interaction.document_has_history ||
       simulator->scenario.state.detail_interaction.document_main_start != 0 ||
       !lv_obj_has_flag(simulator->renderer->detail.history_content, LV_OBJ_FLAG_HIDDEN)) {
        fprintf(stderr, "History must not occupy space above Primary\n");
        return false;
    }
    return true;
}

static bool run_capture_suite(simulator_t *simulator,
                              const char *directory,
                              sv_sim_scenario_kind_t fixture_kind)
{
    if(!sv_sim_capture_prepare_directory(directory)) return false;
    if(!validate_interactive_motion_progression(simulator)) return false;
    if(!validate_mission_marker_geometry(simulator)) return false;
    if (!validate_mission_agent_icons(simulator)) return false;
    if(!validate_detail_geometry(simulator)) return false;
    if(!run_boot_capture_suite(simulator, directory)) return false;
    if(!run_ota_capture_suite(simulator, directory)) return false;
    if(!capture_fixture(simulator, directory, fixture_kind)) return false;
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_DONE)) {
        return false;
    }
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_WORKING)) {
        return false;
    }
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_LOADING)) {
        return false;
    }
    if(!capture_detail_fixture(simulator,
                               directory,
                               SV_SIM_SCENARIO_WORKING_OUTPUT)) {
        return false;
    }
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_WAITING)) {
        return false;
    }
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_ERROR)) {
        return false;
    }
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_IDLE)) {
        return false;
    }
    if(!capture_detail_fixture(simulator, directory, SV_SIM_SCENARIO_UNKNOWN)) {
        return false;
    }
    if(!run_detail_top_boundary_capture_suite(simulator,
                                  directory,
                                  SV_SIM_SCENARIO_WORKING,
                                  "working")) return false;
    if(!run_detail_top_boundary_capture_suite(simulator,
                                  directory,
                                  SV_SIM_SCENARIO_DONE,
                                  "done")) return false;
    if(!run_working_scroll_header_capture_suite(simulator, directory)) {
        return false;
    }
    if(!run_voice_capture_suite(simulator, directory)) return false;
    if(!run_sequence(simulator,
                     directory,
                     "focus-next",
                     SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT,
                     0U)) return false;
    if(!run_sequence(simulator,
                     directory,
                     "focus-working",
                     SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT,
                     1U)) return false;
    if(!run_sequence(simulator,
                     directory,
                     "list-scroll",
                     SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT,
                     3U)) return false;
    if(!run_sequence(simulator,
                     directory,
                     "page-detail",
                     SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL,
                     0U)) return false;
    if(!run_sequence(simulator,
                     directory,
                     "page-detail-working",
                     SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL,
                     2U)) return false;
    if(!capture_empty_working_detail(simulator, directory)) return false;
    if(!run_back_sequence(simulator, directory)) return false;
    if(!capture_diagnostics(simulator, directory)) return false;
    if(!run_detail_scroll_sequence(simulator,
                                   directory,
                                   "detail-scroll-down",
                                   true)) return false;
    if(!run_detail_scroll_sequence(simulator,
                                   directory,
                                   "detail-scroll-up",
                                   false)) return false;
    return run_detail_scroll_hold_sequence(simulator, directory);
}

/* Only the original content should be used to cover each detail: the content/font remains unchanged, and the fade-in for groups and the fade-out for the main text are consistent. */
static bool page_motion_failure(const char *name, int line)
{
    fprintf(stderr, "%s: motion matrix failed at line %d\n", name, line);
    return false;
}

static bool header_center_matches(lv_obj_t *object, lv_obj_t *bar, int32_t height)
{
    lv_area_t object_area, bar_area;
    lv_obj_get_coords(object, &object_area);
    lv_obj_get_coords(bar, &bar_area);
    int32_t error = 2 * (object_area.y1 - bar_area.y1) + height - lv_obj_get_height(bar);
    return error >= -1 && error <= 1;
}

/* The icon file should have a white space around the asymmetric background: Verify the actual color pattern, rather than using a 40px image frame. */
static bool provider_icon_is_centered(lv_obj_t *image, lv_obj_t *bar)
{
    const lv_image_dsc_t *source = lv_image_get_src(image);
    if(source == NULL || source->header.cf != LV_COLOR_FORMAT_ARGB8888) return false;
    int32_t top = source->header.h, bottom = -1;
    uint32_t stride = source->header.stride ? source->header.stride : source->header.w * 4U;
    for(uint32_t y = 0; y < source->header.h; ++y) {
        for(uint32_t x = 0; x < source->header.w; ++x) {
            const uint8_t *pixel = source->data + y * stride + x * 4;
            uint8_t low = pixel[0], high = pixel[0];
            for(unsigned c = 1; c < 3; ++c) {
                if(pixel[c] < low) low = pixel[c];
                if(pixel[c] > high) high = pixel[c];
            }
            if(pixel[3] > 32 && high - low > 24) {
                if((int32_t)y < top) top = y;
                if((int32_t)y > bottom) bottom = y;
            }
        }
    }
    if(bottom < top) return false;
    lv_area_t image_area, bar_area;
    lv_obj_get_coords(image, &image_area);
    lv_obj_get_coords(bar, &bar_area);
    int32_t error = 2 * (image_area.y1 - bar_area.y1) + top + bottom -
        (lv_obj_get_height(bar) - 1);
    if(error < -1 || error > 1) {
        fprintf(stderr, "provider icon visible-center offset: %ld half-pixels\n", (long)error);
        return false;
    }
    return true;
}

/* Simulate P4 facade calls: The render parameter is a temporary snapshot, which only ticks once and does not depend on the simulator's post-processing. */
static bool check_shared_motion_lifecycle(simulator_t *simulator)
{
    reset_simulator(simulator, SV_SIM_SCENARIO_WAITING);
    pump_at(simulator, simulator->now_ms + 1200);
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
    pump_at(simulator, simulator->now_ms + 240);
    sv_dashboard_lvgl_t *r = simulator->renderer;
    sv_dashboard_lvgl_stop_animations(r);
    int32_t stopped[10];
    memcpy(stopped, r->staggered_motion.value, sizeof(stopped));
    sv_dashboard_lvgl_tick(r, simulator->now_ms + 20);
    if(sv_dashboard_page_motion_controllers(&r->staggered_motion) != 0 ||
       memcmp(stopped, r->staggered_motion.value, sizeof(stopped)) != 0) return false;
    sv_dashboard_render_state_t temporary = simulator->scenario.render_state;
    sv_dashboard_lvgl_render(r, &temporary, simulator->now_ms + 30);
    if(memcmp(stopped, r->staggered_motion.value, sizeof(stopped)) != 0) return false;
    int32_t cached_scroll = r->staggered_motion.document_scroll_y;
    temporary.detail_interaction.document_scroll_y = 123456;
    temporary.detail_index = UINT8_MAX;
    sv_dashboard_lvgl_tick(r, simulator->now_ms + 40);
    if(r->staggered_motion.document_scroll_y != cached_scroll) return false;
    sv_dashboard_lvgl_render_diagnostics(r, &simulator->scenario.diagnostics_presentation,
                                         simulator->now_ms + 50);
    sv_dashboard_lvgl_tick(r, simulator->now_ms + 60);
    if(!lv_obj_has_flag(r->detail_cover, LV_OBJ_FLAG_HIDDEN) ||
       sv_dashboard_page_motion_controllers(&r->staggered_motion) != 0) return false;
    puts("shared P4 motion: stop/resume, temporary snapshot lifetime, Diagnostics interruption PASS");
    return true;
}

static void count_page_motion_invalidations(lv_event_t *event)
{
    ++*(size_t *)lv_event_get_user_data(event);
}

static bool check_page_motion_regressions(simulator_t *simulator)
{
    bool ok = true;
    reset_simulator(simulator, SV_SIM_SCENARIO_WAITING);
    pump_at(simulator, simulator->now_ms + 1200);
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
    pump_at(simulator, simulator->now_ms + 1200);
    sv_dashboard_lvgl_t *r = simulator->renderer;
    size_t invalidations = 0;
    uint32_t event_index = lv_display_get_event_count(simulator->display);
    lv_display_add_event_cb(simulator->display, count_page_motion_invalidations,
                            LV_EVENT_INVALIDATE_AREA, &invalidations);
    /* Advance the page controller individually, excluding periodic animations such as the status light sphere. */
    for(unsigned i = 0; i < 10; ++i) {
        sv_dashboard_page_motion_present(&r->staggered_motion, r, NULL,
                                          simulator->now_ms + i * 20);
        lv_obj_update_layout(r->root);
    }
    lv_display_delete_event(simulator->display, event_index);
    printf("waiting settled page controller invalidations: %zu (expected 0)\n", invalidations);
    ok = invalidations == 0;

    /* When the selection box is switching back, return: Exiting only changes the page appearance, without continuing to play the internal animations. */
    for(unsigned step = 0; step < 3 && !r->staggered_motion.selection_active; ++step) {
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN)) return false;
        pump_at(simulator, simulator->now_ms + 50);
    }
    if(!r->config.reduced_motion && !r->staggered_motion.selection_active) return false;
    int32_t selection_before[4];
    memcpy(selection_before, r->staggered_motion.selection_value, sizeof(selection_before));
    uint64_t outgoing_task_id = r->detail.task_id;
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return false;
    pump_at(simulator, simulator->now_ms + 60);
    ok = ok && !r->staggered_motion.selection_active &&
        memcmp(selection_before, r->staggered_motion.selection_value, sizeof(selection_before)) == 0;
    if(!r->config.reduced_motion) {
        sv_dashboard_render_state_t refresh = simulator->scenario.render_state;
        refresh.revision++;
        sv_dashboard_lvgl_render(r, &refresh, simulator->now_ms);
        ok = ok && r->detail.task_id == outgoing_task_id &&
            memcmp(selection_before, r->staggered_motion.selection_value, sizeof(selection_before)) == 0;
    }
    printf("Waiting exit retains selection and outgoing content: %s\n", ok ? "PASS" : "FAIL");

    reset_simulator(simulator, SV_SIM_SCENARIO_DONE);
    pump_at(simulator, simulator->now_ms + 1200);
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
    pump_at(simulator, simulator->now_ms + 1200);
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN)) return false;
    pump_at(simulator, simulator->now_ms + 700);
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return false;
    pump_at(simulator, simulator->now_ms + 60);
    int32_t before = lv_obj_get_y(r->detail.track);
    if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return false;
    pump_at(simulator, simulator->now_ms);
    int32_t after = lv_obj_get_y(r->detail.track);
    if(!r->config.reduced_motion) {
        printf("Primary exit reversal document y: %ld -> %ld (expected continuous)\n",
               (long)before, (long)after);
        ok = ok && before == after;
    }
    pump_at(simulator, simulator->now_ms + 1200);
    /* OPEN_DETAIL Back to Primary; the default interaction state is not enabled yet. document_scroll_y */
    lv_area_t main_area, viewport_area;
    lv_obj_get_coords(r->detail.main_content, &main_area);
    lv_obj_get_coords(r->detail.viewport, &viewport_area);
    printf("reopened Primary top: %ld, viewport top: %ld\n",
           (long)main_area.y1, (long)viewport_area.y1);
    ok = ok && main_area.y1 == viewport_area.y1;
    printf("page motion regressions: %s\n", ok ? "PASS" : "FAIL");
    return ok;
}

static bool check_all_page_motion(simulator_t *simulator, const char *directory)
{
    static const sv_sim_scenario_kind_t kinds[] = {
        SV_SIM_SCENARIO_WAITING, SV_SIM_SCENARIO_DONE, SV_SIM_SCENARIO_WORKING,
        SV_SIM_SCENARIO_LOADING, SV_SIM_SCENARIO_WORKING_OUTPUT,
        SV_SIM_SCENARIO_ERROR, SV_SIM_SCENARIO_IDLE, SV_SIM_SCENARIO_UNKNOWN,
    };
    simulator->motion_demo_enabled = false;
    for(unsigned k = 0; k < sizeof(kinds)/sizeof(kinds[0]); ++k) {
        const char *name = sv_sim_scenario_name(kinds[k]);
        reset_simulator(simulator, kinds[k]);
        pump_at(simulator, simulator->now_ms + 1200);
        for(unsigned i = 0; i < 2; ++i) {
            sv_dashboard_lvgl_provider_card_t *card = &simulator->renderer->mission_board.provider_cards[i];
            if(lv_obj_is_visible(card->image) && !provider_icon_is_centered(card->image,
                simulator->renderer->mission_board.header_scrim)) return page_motion_failure(name, __LINE__);
            lv_obj_t *labels[] = {card->name, card->primary_roll.base, card->support_primary, card->secondary_roll.base};
            for(unsigned j = 0; j < 4; ++j) {
                if(lv_obj_is_visible(labels[j]) && !header_center_matches(labels[j],
                    simulator->renderer->mission_board.header_scrim,
                    lv_font_get_line_height(lv_obj_get_style_text_font(labels[j], 0)))) {
                    fprintf(stderr, "%s: list font line is not centered\n", name);
                    return false;
                }
            }
        }
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) return page_motion_failure(name, __LINE__);
        sv_dashboard_lvgl_detail_page_t *p = &simulator->renderer->detail;
        lv_obj_t *body = !lv_obj_has_flag(p->waiting_question, LV_OBJ_FLAG_HIDDEN) ? p->waiting_question :
            !lv_obj_has_flag(p->main_steps.root, LV_OBJ_FLAG_HIDDEN) ? p->main_steps.root :
            !lv_obj_has_flag(p->current_step, LV_OBJ_FLAG_HIDDEN) ? p->current_step : p->body;
        const lv_font_t *body_font = lv_obj_get_style_text_font(p->body, 0);
        const lv_font_t *header_font = p->header_title_roll.font;
        char saved_body[sizeof(p->body_text)];
        memcpy(saved_body, p->body_text, sizeof(saved_body));
        sv_dashboard_state_t domain = simulator->scenario.state;
        uint32_t start = simulator->now_ms;
        char sequence[80];
        snprintf(sequence, sizeof(sequence), "%s-enter", name);
        for(uint32_t t = 0; t <= 800; t += 40) {
            pump_at(simulator, start + t);
            if(simulator->renderer->logical_controller_count > SV_DASHBOARD_MOTION_MAX_LOGICAL_CONTROLLERS ||
               simulator->renderer->animated_node_count > SV_DASHBOARD_PAGE_MOTION_MAX_NODES) {
                fprintf(stderr, "%s: motion bounds exceeded controllers=%u nodes=%u\n", name,
                    simulator->renderer->logical_controller_count, simulator->renderer->animated_node_count);
                return false;
            }
            if(!header_center_matches(p->header_title_roll.current, p->header_root,
                    lv_font_get_line_height(p->header_title_roll.font)) ||
               !header_center_matches(p->header_marker.root, p->header_root,
                    lv_obj_get_height(p->header_marker.root))) {
                fprintf(stderr, "%s: detail font line or status orb is not centered\n", name);
                return false;
            }
            const int32_t expected_viewport_y = SV_DASHBOARD_LVGL_HEADER_H +
                (kinds[k] == SV_SIM_SCENARIO_WAITING ? SV_DASHBOARD_LVGL_DETAIL_WAITING_HEADER_H : 0);
            if(lv_obj_get_height(simulator->renderer->mission_board.header_scrim) != SV_DASHBOARD_LVGL_HEADER_H ||
               lv_obj_get_height(p->header_root) != SV_DASHBOARD_LVGL_HEADER_H ||
               lv_obj_get_y(p->viewport) != expected_viewport_y ||
               memcmp(&domain, &simulator->scenario.state, sizeof(domain)) != 0 ||
               memcmp(saved_body, p->body_text, sizeof(saved_body)) != 0 ||
               lv_obj_get_style_text_font(p->body, 0) != body_font ||
               p->header_title_roll.font != header_font) {
                fprintf(stderr, "%s: presentation changed content/font/domain\n", name);
                return page_motion_failure(name, __LINE__);
            }
            if(!simulator->renderer->config.reduced_motion && (t == 160 || t == 240)) {
                lv_opa_t heading_opa = lv_obj_get_style_opa(p->working_section_header.root, 0);
                lv_opa_t body_opa = lv_obj_get_style_opa(body, 0);
                if(heading_opa <= body_opa || heading_opa == 0 || body_opa == LV_OPA_COVER ||
                   lv_obj_get_style_translate_x(body, 0) <= 0 ||
                   lv_obj_get_x(simulator->renderer->detail_cover) != 0) {
                    fprintf(stderr, "%s: missing staggered fade/translation at %u (header=%u body=%u)\n",
                        name, t, heading_opa, body_opa);
                    return page_motion_failure(name, __LINE__);
                }
            }
            if(t == SV_DASHBOARD_MOTION_DETAIL_ENTER_MS &&
               (lv_obj_get_style_opa(p->working_section_header.root, 0) != LV_OPA_COVER ||
                lv_obj_get_style_opa(body, 0) != LV_OPA_COVER ||
                lv_obj_get_style_translate_x(body, 0) != 0 ||
                simulator->renderer->staggered_motion.transition_active)) {
                return page_motion_failure(name, __LINE__);
            }
            if(directory != NULL && !capture_frame(simulator, directory, sequence, t)) return page_motion_failure(name, __LINE__);
        }
        if(lv_obj_get_style_opa(body, 0) != LV_OPA_COVER || lv_obj_get_style_translate_x(body, 0) != 0) return page_motion_failure(name, __LINE__);
        (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
        pump_at(simulator, simulator->now_ms + 700);
        if(simulator->scenario.state.detail_interaction.page != SV_DETAIL_PAGE_MAIN ||
           simulator->scenario.state.detail_interaction.document_has_history ||
           simulator->scenario.state.detail_interaction.document_scroll_y != 0 ||
           !lv_obj_has_flag(p->history_content, LV_OBJ_FLAG_HIDDEN)) return page_motion_failure(name, __LINE__);
        /* Primary is exiting during scrolling, and the main text groups fade out, with the position remaining the same as the previous frame. */
        (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
        pump_at(simulator, simulator->now_ms + 60);
        int32_t before_y = lv_obj_get_y(p->track);
        if(!apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return page_motion_failure(name, __LINE__);
        start = simulator->now_ms;
        snprintf(sequence, sizeof(sequence), "%s-detail-exit", name);
        for(uint32_t t = 0; t <= 480; t += 40) {
            pump_at(simulator, start + t);
            if(t < 440 && lv_obj_get_y(p->track) != before_y) return page_motion_failure(name, __LINE__);
            if(!simulator->renderer->config.reduced_motion && t == 160) {
                lv_opa_t body_opa = lv_obj_get_style_opa(body, 0);
                if(body_opa == 0 || body_opa == LV_OPA_COVER) return page_motion_failure(name, __LINE__);
            }
            if(directory != NULL && !capture_frame(simulator, directory, sequence, t)) return page_motion_failure(name, __LINE__);
        }
        if(!lv_obj_has_flag(simulator->renderer->detail_cover, LV_OBJ_FLAG_HIDDEN)) return page_motion_failure(name, __LINE__);
        printf("all-page-motion %s: content/font, stagger, scroll, Primary exit PASS\n", name);
    }
    return true;
}

/* ---- plugin switcher capture ------------------------------------------- */

static bool plugin_report(const char *name, bool ok)
{
    printf("PLUGIN_SWITCHER %-48s %s\n", name, ok ? "PASS" : "FAIL");
    return ok;
}

static bool plugin_press(simulator_t *simulator, sv_plugin_switcher_input_t input)
{
    sv_sim_plugin_switcher_t *plugins = &simulator->plugin_switcher;
    /* Mirror RETURN before opening, including an unconfirmed handoff. */
    if(input == SV_PLUGIN_SWITCHER_INPUT_KEY4 && !plugins->streaming &&
       !sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(&plugins->flow)) {
        simulator->host_takeover_pending = false;
        if(host_session_active(simulator)) {
            (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
        }
    }
    const bool consumed = sv_sim_plugin_switcher_input(plugins, input, simulator->now_ms);
    if(plugins->session_list_requested) {
        plugins->session_list_requested = false;
        if(simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
            (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
        }
    }
    return consumed;
}

/* Exercise the SDL keyboard mapping, including Return as KEY2. */
static bool plugin_key_press(simulator_t *simulator, SDL_Scancode key)
{
    Uint8 keyboard[SDL_NUM_SCANCODES] = {0};
    keyboard[key] = 1U;
    const bool consumed = update_plugin_switcher_keyboard(simulator, keyboard);
    finish_keyboard(simulator, keyboard);
    keyboard[key] = 0U;
    finish_keyboard(simulator, keyboard);
    return consumed;
}

static bool plugin_capture(simulator_t *simulator, const char *directory, const char *name,
                           uint32_t offset_ms)
{
    return capture_frame(simulator, directory, name, offset_ms);
}

static sv_dashboard_lvgl_plugin_switcher_phase_t plugin_phase(const simulator_t *simulator)
{
    return sv_dashboard_lvgl_plugin_switcher_phase(&simulator->plugin_switcher.flow.view);
}

static const sv_plugin_switcher_t *plugin_model(const simulator_t *simulator)
{
    return &simulator->plugin_switcher.flow.model;
}

static bool plugin_focus_is(const simulator_t *simulator, uint32_t id)
{
    const sv_plugin_switcher_item_t *item = sv_plugin_switcher_focused(plugin_model(simulator));
    return item != NULL && item->id == id;
}

static bool plugin_object_visible(const lv_obj_t *object)
{
    return object != NULL && !lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN);
}

/* Settles motion and waits out the simulated host. */
static void plugin_settle(simulator_t *simulator, uint32_t ms)
{
    pump_at(simulator, simulator->now_ms + ms);
    pump_at(simulator, simulator->now_ms + 1U);
}

/* True when font, with its fallbacks, has a glyph for every character. */
static bool plugin_glyphs_present(const lv_font_t *font, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while(*p != 0U) {
        uint32_t letter = *p;
        size_t extra = letter >= 0xF0U ? 3U : letter >= 0xE0U ? 2U : letter >= 0xC0U ? 1U : 0U;
        letter &= extra == 3U ? 0x07U : extra == 2U ? 0x0FU : extra == 1U ? 0x1FU : 0x7FU;
        ++p;
        for(; extra > 0U && *p != 0U; --extra, ++p) letter = (letter << 6) | (*p & 0x3FU);
        lv_font_glyph_dsc_t glyph;
        if(letter > 0x20U && !lv_font_get_glyph_dsc(font, &glyph, letter, 0U)) return false;
    }
    return true;
}

static bool run_plugin_switcher_capture(simulator_t *simulator, const char *directory,
                                        bool reduced_motion)
{
    if(directory == NULL || !sv_sim_capture_prepare_directory(directory)) return false;
    sv_sim_plugin_switcher_t *plugins = &simulator->plugin_switcher;
    const sv_dashboard_lvgl_plugin_switcher_t *view = &plugins->flow.view;
    const uint32_t morph_ms = reduced_motion ? 0U : SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH_MS;
    bool ok = true;

    reset_simulator(simulator, SV_SIM_SCENARIO_MULTI_TASK);
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_NONE, simulator->now_ms);
    plugin_settle(simulator, 400U);
    ok &= plugin_report("1 no catalog: KEY4 keeps the old route",
        !plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4) &&
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN);

    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);
    ok &= plugin_report("2 a catalog makes the switcher available",
        sv_dashboard_lvgl_plugin_switcher_flow_available(&plugins->flow));
    /* Cards: Agent Monitor, Lyrics (cannot start), Meeting, Music Player, To-do. */
    const uint32_t lyrics = sv_sim_plugin_switcher_id_of(plugins, "Lyrics");
    const uint32_t meeting = sv_sim_plugin_switcher_id_of(plugins, "Meeting");
    const uint32_t todo = sv_sim_plugin_switcher_id_of(plugins, "To-do");

    /* Chinese session titles: the list draws them with its CJK fallback, and
     * the Agent Monitor face draws bars, so neither shows a box. */
    static const char k_title_a[] = "\xE4\xBF\xAE\xE5\xA4\x8D\xE7\x99\xBB\xE5\xBD\x95"
        "\xE9\xA1\xB5\xE7\x9A\x84\xE4\xB8\xAD\xE6\x96\x87\xE6\x98\xBE\xE7\xA4\xBA";
    static const char k_title_b[] = "\xE6\x95\xB4\xE7\x90\x86\xE5\x8D\x81\xE4\xBA\x8C"
        "\xE6\x9C\x88\xE5\x8F\x91\xE5\xB8\x83\xE8\xAF\xB4\xE6\x98\x8E";
    const bool renamed = sv_sim_scenario_set_task_title(&simulator->scenario, 0U, k_title_a) &&
                         sv_sim_scenario_set_task_title(&simulator->scenario, 1U, k_title_b);
    plugin_settle(simulator, 1000U);
    ok &= plugin_capture(simulator, directory, "00-session-list", 0U);
    const lv_font_t *title_font =
        sv_ui_font_with_mission_cjk_fallback(&slashvibe_font_space_grotesk_28);
    const lv_font_t *title_bold =
        sv_ui_font_with_mission_cjk_bold_fallback(&space_grotesk_700_28);
    ok &= plugin_report("2b Chinese session titles have glyphs in the list fonts",
        renamed && plugin_glyphs_present(title_font, k_title_a) &&
        plugin_glyphs_present(title_font, k_title_b) &&
        plugin_glyphs_present(title_bold, k_title_a) &&
        plugin_glyphs_present(title_bold, k_title_b));

    /* Open over Agent Monitor: focus on its card in the middle. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("3 KEY4 opens the row on Agent Monitor (event 1, 0)",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW &&
        plugin_focus_is(simulator, 0U) &&
        lv_obj_get_x(view->cards[0].frame) == SV_PLUGIN_SWITCHER_ROW_CENTER_X &&
        lv_obj_get_width(view->cards[0].frame) == SV_PLUGIN_SWITCHER_ROW_CARD &&
        plugin_object_visible(view->ring) &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_OPENED, 0U));
    ok &= plugin_report("3b cards are outlined; the focus ring replaces the outline",
        lv_obj_get_style_border_width(view->cards[2].frame, 0) == 2 &&
        lv_color_to_u32(lv_obj_get_style_border_color(view->cards[2].frame, 0)) ==
            lv_color_to_u32(lv_color_hex(SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE)) &&
        lv_obj_get_style_border_width(view->cards[0].frame, 0) == 0);
    /* The face is the whole 224 x 224 thumbnail, scaled to the card without
     * cropping more than the last sub-pixel. */
    lv_point_t pivot = {-1, -1};
    lv_image_get_pivot(view->cards[2].image, &pivot);
    const int32_t face_w = (int32_t)lv_image_get_scale(view->cards[2].image) *
                           (int32_t)SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_SIDE / 256;
    ok &= plugin_report("3c the thumbnail fills the card at scale, not cropped",
        view->cards[2].serial != 0U && !view->cards[2].name_face &&
        lv_image_get_inner_align(view->cards[2].image) == LV_IMAGE_ALIGN_TOP_LEFT &&
        pivot.x == 0 && pivot.y == 0 &&
        face_w >= SV_PLUGIN_SWITCHER_ROW_CARD && face_w <= SV_PLUGIN_SWITCHER_ROW_CARD + 1);
    lv_area_t frame_area, image_area;
    lv_obj_get_coords(view->cards[2].frame, &frame_area);
    lv_obj_get_coords(view->cards[2].image, &image_area);
    ok &= plugin_report("3f the outline does not shift the face",
        image_area.x1 == frame_area.x1 && image_area.y1 == frame_area.y1);
    ok &= plugin_report("3d Agent Monitor face drawn, not the plugin name face",
        view->agent_face_drawn && !view->cards[0].name_face);
    static const char *const k_states[4] = {"waiting", "working", "ready", "idle"};
    const uint16_t states[4] = {view->status_values.waiting, view->status_values.working,
                                view->status_values.ready, view->status_values.idle};
    bool top_bar = plugin_object_visible(view->battery) && plugin_object_visible(view->clock) &&
                   lv_obj_get_x(view->counts) + lv_obj_get_width(view->counts) <
                       lv_obj_get_x(view->clock_group);
    for(size_t i = 0U; i < 4U; ++i) {
        char expected[24];
        snprintf(expected, sizeof(expected), "%u %s", (unsigned)states[i], k_states[i]);
        top_bar &= strcmp(lv_label_get_text(view->count_labels[i]), expected) == 0;
    }
    ok &= plugin_report("3e top bar: session counts left, battery and clock right", top_bar);
    ok &= plugin_capture(simulator, directory, "01-row-open", 0U);

    /* Row slide right, then wrap left past Agent Monitor to the last card. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    const uint32_t slide_t0 = simulator->now_ms;
    pump_at(simulator, slide_t0 + SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS / 2U);
    const bool sliding = reduced_motion || view->slide_px != 0;
    ok &= plugin_capture(simulator, directory, "02-row-slide", SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS / 2U);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    ok &= plugin_report("4 joystick right slides the row to the next card",
        sliding && view->slide_px == 0 && plugin_focus_is(simulator, lyrics) &&
        lv_obj_get_x(view->cards[1].frame) == SV_PLUGIN_SWITCHER_ROW_CENTER_X);
    ok &= plugin_capture(simulator, directory, "02-row-slide", SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    ok &= plugin_report("5 row wraps from the first card to the last",
        plugin_focus_is(simulator, todo) &&
        lv_obj_get_x(view->cards[0].frame) ==
            SV_PLUGIN_SWITCHER_ROW_CENTER_X + SV_PLUGIN_SWITCHER_ROW_PITCH);
    ok &= plugin_capture(simulator, directory, "03-row-wrap", 0U);
    ok &= plugin_report("6 Up and Down do nothing in the row",
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_UP) &&
        plugin_focus_is(simulator, todo));

    /* A plugin that cannot start: red name, dim face, Can't start beside it. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    ok &= plugin_report("7 Can't start beside the focused Lyrics card",
        plugin_focus_is(simulator, lyrics) && plugin_object_visible(view->status) &&
        view->cards[1].dimmed && view->cards[1].name_face &&
        strcmp(lv_label_get_text(view->status), "Can\xE2\x80\x99t start") == 0);
    ok &= plugin_capture(simulator, directory, "04-row-cannot-start", 0U);

    /* KEY4: morph into the overview, focus unchanged. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    const uint32_t morph_t0 = simulator->now_ms;
    bool morph = true;
    if(!reduced_motion) {
        pump_at(simulator, morph_t0 + morph_ms / 2U);
        morph = plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH &&
                !plugin_object_visible(view->cards[1].label) &&
                lv_obj_get_width(view->cards[1].frame) < SV_PLUGIN_SWITCHER_ROW_CARD &&
                lv_obj_get_width(view->cards[1].frame) > SV_PLUGIN_SWITCHER_GRID_CARD;
        ok &= plugin_capture(simulator, directory, "05-morph", morph_ms / 2U);
        morph &= !plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT) ||
                 plugin_focus_is(simulator, lyrics);
    }
    pump_at(simulator, morph_t0 + morph_ms);
    morph &= plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID &&
             plugin_focus_is(simulator, lyrics) &&
             lv_obj_get_width(view->cards[1].frame) == SV_PLUGIN_SWITCHER_GRID_CARD &&
             lv_obj_get_x(view->cards[1].frame) ==
                 SV_PLUGIN_SWITCHER_GRID_X + 1 * SV_PLUGIN_SWITCHER_GRID_PITCH_X &&
             plugin_object_visible(view->cards[1].label) &&
             (int32_t)lv_image_get_scale(view->cards[2].image) *
                 (int32_t)SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_SIDE / 256 ==
                 SV_PLUGIN_SWITCHER_GRID_CARD &&
             lv_obj_get_style_clip_corner(view->cards[2].frame, 0) &&
             !plugin_object_visible(view->track) &&
             sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_OPENED, 0U);
    ok &= plugin_report(reduced_motion ? "8 KEY4 enters the overview (no motion)" :
                                         "8 KEY4 morphs into the overview, focus kept", morph);
    ok &= plugin_capture(simulator, directory, "05-morph", morph_ms);

    /* Overview edges do not wrap. */
    for(unsigned i = 0U; i < 4U; ++i) plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    const bool right_edge = plugin_focus_is(simulator, todo);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_DOWN);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_UP);
    ok &= plugin_report("9 overview stops at the edges",
        right_edge && plugin_focus_is(simulator, todo));
    ok &= plugin_report("9b overview: Lyrics keeps a dimmed outline, To-do a ring",
        lv_obj_get_style_border_width(view->cards[1].frame, 0) == 2 &&
        view->cards[1].dimmed &&
        lv_color_to_u32(lv_obj_get_style_border_color(view->cards[1].frame, 0)) !=
            lv_color_to_u32(lv_obj_get_style_border_color(view->cards[2].frame, 0)) &&
        lv_obj_get_style_border_width(view->cards[4].frame, 0) == 0);
    plugin_settle(simulator, 20U);
    ok &= plugin_capture(simulator, directory, "06-grid", 0U);

    /* KEY4 in the overview and KEY3 in the row close to Agent Monitor. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("10 KEY4 in the overview closes to the page (event 2, 0)",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN &&
        !plugins->streaming &&
        simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_LIST &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_CLOSED, 0U));
    ok &= plugin_capture(simulator, directory, "07-grid-closed", 0U);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("10b it opens again on the row",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW &&
        plugin_focus_is(simulator, 0U));
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("11 KEY3 closes to the page it opened on (event 2, 0)",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN &&
        !plugins->streaming &&
        simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_LIST &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_CLOSED, 0U));
    ok &= plugin_capture(simulator, directory, "08-closed", 0U);

    /* KEY2 enters a plugin: the switcher holds until the host streams. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
    plugin_settle(simulator, 20U);
    const bool held = plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_SELECTED,
                                          meeting);
    plugin_settle(simulator, SV_SIM_PLUGIN_STREAM_DELAY_MS);
    ok &= plugin_report("12 KEY2 enters Meeting (event 3); its stream replaces the hold",
        held && plugins->streaming && plugins->streaming_id == meeting &&
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN);
    ok &= plugin_capture(simulator, directory, "09-enter-plugin", 0U);

    /* KEY4 over the streamed plugin opens on its card; KEY3 goes back to it. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("13 KEY4 over a plugin opens on its card (event 1)",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW &&
        plugin_focus_is(simulator, meeting) && !plugins->streaming &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_OPENED,
                                          meeting));
    ok &= plugin_capture(simulator, directory, "10-open-over-plugin", 0U);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
    const bool closed_to_plugin =
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_CLOSED, meeting) &&
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD;
    plugin_settle(simulator, SV_SIM_PLUGIN_STREAM_DELAY_MS + 20U);
    ok &= plugin_report("14 KEY3 returns to the plugin it opened over (event 2)",
        plugins->streaming && plugins->streaming_id == meeting &&
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN &&
        closed_to_plugin);

    /* KEY2 on a plugin that cannot start shows its page. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
    plugin_settle(simulator, SV_SIM_PLUGIN_STREAM_DELAY_MS + 20U);
    ok &= plugin_report("15 KEY2 on Lyrics shows its Can't start page",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_PAGE &&
        plugin_object_visible(view->page) && !plugins->streaming &&
        strcmp(lv_label_get_text(view->page_title), "Lyrics") == 0 &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_SELECTED, lyrics));
    ok &= plugin_capture(simulator, directory, "11-cannot-start-page", 0U);

    /* From the page, KEY4 opens on Lyrics; KEY2 on Agent Monitor shows the list. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    const bool from_page = plugin_focus_is(simulator, lyrics) &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_OPENED, lyrics);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    const bool on_agent = plugin_focus_is(simulator, 0U);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
    plugin_settle(simulator, 400U);
    ok &= plugin_report("16 KEY2 on Agent Monitor returns to the session list",
        from_page && on_agent &&
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN &&
        simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_LIST &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_SELECTED, 0U));
    ok &= plugin_capture(simulator, directory, "12-agent-monitor", 0U);

    /* KEY4 from a Mac session ends the session and opens the row. */
    if(apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL)) {
        set_host_session(simulator, true);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
        ok &= plugin_report("17 KEY4 during Mac control ends it and opens the row",
            !host_session_active(simulator) &&
            plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
        plugin_settle(simulator, 400U);
        ok &= plugin_report("18 KEY3 then shows the same Detail",
            simulator->scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
            plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN);
        (void)apply_semantic_input(simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
        plugin_settle(simulator, 600U);
    } else {
        ok &= plugin_report("17 open Detail for the Mac session check", false);
    }

    /* One plugin: two cards, no wrap. */
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_ONE, simulator->now_ms);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    ok &= plugin_report("19 one plugin: two cards, the row does not wrap",
        plugin_model(simulator)->count == 2U && plugin_focus_is(simulator, 0U));
    ok &= plugin_capture(simulator, directory, "13-row-one-plugin", 0U);
    /* LVGL shortens the label in place. Moving focus must not discard its thumbnail. */
    snprintf(plugins->plugins[0].name, sizeof(plugins->plugins[0].name),
             "Music Player with a very long display name");
    sv_dashboard_lvgl_plugin_switcher_flow_set_catalog(
        &plugins->flow, true, ++plugins->revision, 0U, plugins->plugins,
        plugins->plugin_count, simulator->now_ms);
    plugin_settle(simulator, 20U);
    const uint32_t serial = view->cards[1].serial;
    const bool dotted = strstr(lv_label_get_text(view->cards[1].label), "...") != NULL;
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    ok &= plugin_report("19b a dotted name keeps its thumbnail on a focus move",
        dotted && serial != 0U && view->cards[1].serial == serial &&
        plugin_focus_is(simulator, plugins->plugins[0].id));
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);

    /* Twenty plugins: the overview scrolls a row past the third. */
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_TWENTY, simulator->now_ms);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, 20U);
    ok &= plugin_capture(simulator, directory, "14-row-twenty", 0U);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, morph_ms + 20U);
    const bool bar = plugin_object_visible(view->track) &&
        lv_obj_get_y(view->thumb) == 0;
    ok &= plugin_report("20b a Chinese plugin name has glyphs in the label fonts",
        plugin_glyphs_present(view->config.grid_label,
                              plugin_model(simulator)->items[20].name) &&
        plugin_glyphs_present(view->config.grid_label_focus,
                              plugin_model(simulator)->items[20].name) &&
        plugin_glyphs_present(view->config.label, plugin_model(simulator)->items[20].name));
    ok &= plugin_capture(simulator, directory, "15-grid-twenty", 0U);
    for(unsigned i = 0U; i < 3U; ++i) plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_DOWN);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("20 >15 cards: scrollbar; Down on row 3 scrolls a row",
        bar && plugin_model(simulator)->first_row == 1U && plugin_model(simulator)->focus == 15U &&
        lv_obj_get_y(view->thumb) > 0 &&
        lv_obj_get_y(view->cards[15].frame) ==
            SV_PLUGIN_SWITCHER_GRID_Y + 2 * SV_PLUGIN_SWITCHER_GRID_PITCH_Y);
    ok &= plugin_capture(simulator, directory, "16-grid-scrolled", 0U);
    /* The last row holds a Chinese plugin name. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_DOWN);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("20c the last row shows the Chinese plugin name",
        plugin_model(simulator)->focus == 20U && plugin_model(simulator)->first_row == 2U &&
        plugin_object_visible(view->cards[20].label));
    ok &= plugin_capture(simulator, directory, "17-grid-chinese-name", 0U);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
    plugin_settle(simulator, 20U);

    /* The host never streams: back to Agent Monitor after the wait. */
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);
    plugins->host_streams = false;
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_STREAM_WAIT_MS - 100U);
    const bool still_held = plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD;
    plugin_settle(simulator, 200U);
    ok &= plugin_report("21 no stream within 1500 ms: Agent Monitor shows",
        still_held && plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN);
    /* Reopen during selection, then return while focused on a different card. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
    plugin_settle(simulator, 100U);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    ok &= plugin_report("21b KEY4 during selection reopens on the selected plugin",
        plugin_focus_is(simulator, meeting) &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_OPENED, meeting));
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_LEFT);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
    sv_sim_plugin_switcher_remove(plugins, lyrics, simulator->now_ms);
    plugin_settle(simulator, 100U);
    ok &= plugin_report("21c removing the last focused card keeps the origin hold",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_CLOSED, meeting));
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    ok &= plugin_report("21d KEY4 during return reopens on the origin",
        plugin_focus_is(simulator, meeting) &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_OPENED, meeting));
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
    sv_sim_plugin_switcher_remove(plugins, meeting, simulator->now_ms);
    ok &= plugin_report("21e removing the origin cancels the hold",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN &&
        sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_CLOSED, meeting));
    plugins->host_streams = true;
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);

    /* The page's plugin is disabled: Agent Monitor shows. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
    const bool page = plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_PAGE;
    sv_sim_plugin_switcher_remove(plugins, lyrics, simulator->now_ms);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("22 the page's plugin leaves the catalog: Agent Monitor",
        page && plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN);

    /* An open row must stay visible when its previous Can't start page expires. */
    for(unsigned i = 0U; i < 2U; ++i) {
        sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY2);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
        const bool opened_on_lyrics = plugin_focus_is(simulator, lyrics);
        const bool removed = i == 0U;
        if(removed) {
            sv_sim_plugin_switcher_remove(plugins, lyrics, simulator->now_ms);
        } else {
            plugins->plugins[0].cannot_start = false;
            sv_dashboard_lvgl_plugin_switcher_flow_set_catalog(
                &plugins->flow, true, ++plugins->revision, 0U, plugins->plugins,
                plugins->plugin_count, simulator->now_ms);
        }
        const uint32_t origin = removed ? SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID : lyrics;
        const bool row_visible = plugin_object_visible(view->root) &&
            plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW &&
            plugin_focus_is(simulator, origin);
        plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
        ok &= plugin_report(removed ? "22b row stays open when its origin is removed" :
                                      "22c row stays open when its origin can now start",
            opened_on_lyrics && row_visible &&
            sv_sim_plugin_switcher_last_event(plugins, SV_PLUGIN_SWITCHER_EVENT_CLOSED, origin) &&
            plugin_phase(simulator) == (removed ? SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN :
                                                  SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD));
    }

    /* Disconnect while open closes everything; KEY4 then keeps the old route. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_NONE, simulator->now_ms);
    plugin_settle(simulator, 20U);
    ok &= plugin_report("23 catalog withdrawn while open: switcher closes",
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN &&
        !plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4));
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);

    /* A restarted host may reuse IDs, names and thumbnail serials. */
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    const uint32_t reused = view->cards[2].serial;
    const bool had_faces = reused != 0U && view->cards[3].serial != 0U &&
        view->cards[1].name_face;
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_NONE, simulator->now_ms);
    const bool cleared = !view->cards[1].name_face && view->cards[2].serial == 0U;
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);
    plugins->serials[1] = reused;
    plugins->serials[2] = 0U;
    if(plugins->thumbnails[1] != NULL) {
        plugins->thumbnails[1][0] ^= 0xFFU;
    }
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    ok &= plugin_report("24 rebind refreshes reused serials and restores missing faces",
        had_faces && cleared && view->cards[2].serial == reused &&
        view->cards[2].pixels != NULL && plugins->thumbnails[1] != NULL &&
        *(const uint8_t *)view->cards[2].pixels == plugins->thumbnails[1][0] &&
        view->cards[3].serial == 0U && view->cards[3].name_face);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);

    /* The recording beam raises its root once when recording starts. */
    sv_sim_plugin_switcher_set_plugins(plugins, SV_SIM_PLUGIN_SET_FOUR, simulator->now_ms);
    const bool recording = sv_sim_scenario_set_voice_phase(&simulator->scenario,
                                                           SV_HOST_VOICE_RECORDING);
    render_scenario(simulator);
    slashvibe_voice_aurora_runtime_set_audio_level(1.0f);
    plugin_settle(simulator, 2200U);
    const lv_obj_t *beam = lv_obj_get_child(lv_screen_active(), -1);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY4);
    plugin_settle(simulator, 20U);
    const bool beam_on_top = recording && plugin_object_visible(beam) &&
        plugin_object_visible(view->root) &&
        lv_obj_get_height(beam) == SV_DASHBOARD_LVGL_HEADER_H &&
        lv_obj_get_index(beam) > lv_obj_get_index(view->root);
    ok &= plugin_capture(simulator, directory, "18-recording-row", 0U);
    (void)sv_sim_scenario_set_voice_phase(&simulator->scenario, SV_HOST_VOICE_NONE);
    render_scenario(simulator);
    plugin_settle(simulator, 220U);
    ok &= plugin_report("25 beam stays on top while recording, then reveals counts",
        beam_on_top && !plugin_object_visible(beam) && plugin_object_visible(view->counts) &&
        plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW);
    plugin_press(simulator, SV_PLUGIN_SWITCHER_INPUT_KEY3);
    /* Confirm from the row and from the overview using the actual keyboard table. */
    for(unsigned grid = 0U; grid < 2U; ++grid) {
        const sv_sim_plugin_set_t set = grid ? SV_SIM_PLUGIN_SET_TWENTY : SV_SIM_PLUGIN_SET_FOUR;
        sv_sim_plugin_switcher_set_plugins(plugins, set, simulator->now_ms);
        const uint32_t target = sv_sim_plugin_switcher_id_of(plugins, "Meeting");
        bool confirmed = plugin_key_press(simulator, SDL_SCANCODE_4);
        if(grid) {
            confirmed &= plugin_key_press(simulator, SDL_SCANCODE_K);
            plugin_settle(simulator, morph_ms + 20U);
            confirmed &= plugin_key_press(simulator, SDL_SCANCODE_DOWN);
        }
        confirmed &= plugin_model(simulator)->mode ==
            (grid ? SV_PLUGIN_SWITCHER_GRID : SV_PLUGIN_SWITCHER_ROW);
        for(unsigned i = 0U; i < (grid ? 4U : 2U); ++i) {
            confirmed &= plugin_key_press(simulator, SDL_SCANCODE_RIGHT);
        }
        plugin_settle(simulator, SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
        confirmed &= target != 0U && plugin_focus_is(simulator, target) && !plugins->stream_pending;
        if(grid) ok &= plugin_capture(simulator, directory, "19-overview-confirm", 0U);
        confirmed &= plugin_key_press(simulator, SDL_SCANCODE_RETURN);
        confirmed &= sv_sim_plugin_switcher_last_event(
            plugins, SV_PLUGIN_SWITCHER_EVENT_SELECTED, target);
        plugin_settle(simulator, SV_SIM_PLUGIN_STREAM_DELAY_MS + 20U);
        confirmed &= plugins->streaming && plugins->streaming_id == target &&
            plugin_phase(simulator) == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN;
        if(grid) ok &= plugin_capture(simulator, directory, "20-overview-stream", 0U);
        ok &= plugin_report(grid ? "27 Return confirms Meeting from the overview" :
                                  "26 Return confirms Meeting from the row", confirmed);
    }
    ok &= plugin_report("28 firmware mapping, KEY2, stream, sleep and rebind",
                        sv_sim_plugin_switcher_check_runtime(lv_screen_active()));
    printf("PLUGIN_SWITCHER result %s\n", ok ? "PASS" : "FAIL");
    return ok;
}

static void usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [--scenario empty|list|one-task|multi-task|done|working|loading|working-output|waiting|error|idle|unknown|speaking|motion-reference] "
            "[--capture-dir PATH] [--capture-once-dir PATH] "
            "[--capture-ota-dir PATH] "
            "[--capture-motion-reference-dir PATH] "
            "[--capture-waiting-flow-dir PATH] "
            "[--capture-host-focus-dir PATH] "
            "[--capture-plugin-switcher-dir PATH] "
            "[--capture-copy-dir PATH] "
            "[--capture-token-roll-dir PATH] [--capture-voice-beam-dir PATH] [--motion-demo] [--segment1-demo] [--segment1-manual] [--capture-segment1-dir PATH] [--check-segment1] [--reduced-motion]\n",
            program);
}

static bool validate_renderer_lifecycle(
    lv_obj_t *parent,
    const sv_dashboard_lvgl_config_t *config)
{
    const size_t size = sv_dashboard_lvgl_storage_size();
    const size_t alignment = sv_dashboard_lvgl_storage_alignment();
    if(parent == NULL || config == NULL || size == 0U || alignment == 0U) {
        return false;
    }

    uint8_t *allocation = calloc(1U, size + alignment + 1U);
    if(allocation == NULL) return false;
    uintptr_t aligned_address = (uintptr_t)allocation;
    while((aligned_address % alignment) != 0U) ++aligned_address;
    void *aligned_storage = (void *)aligned_address;
    void *misaligned_storage = (void *)(aligned_address + 1U);
    sv_dashboard_lvgl_t *renderer = (sv_dashboard_lvgl_t *)(uintptr_t)1U;
    uint32_t child_count = lv_obj_get_child_count(parent);

    bool valid =
        !sv_dashboard_lvgl_init(&renderer,
                                misaligned_storage,
                                size,
                                parent,
                                config) &&
        renderer == NULL &&
        !sv_dashboard_lvgl_init(&renderer,
                                aligned_storage,
                                size - 1U,
                                parent,
                                config) &&
        renderer == NULL &&
        sv_dashboard_lvgl_init(&renderer,
                               aligned_storage,
                               size,
                               parent,
                               config);
    if(valid) {
        sv_dashboard_lvgl_deinit(&renderer);
        valid = renderer == NULL &&
                lv_obj_get_child_count(parent) == child_count &&
                sv_dashboard_lvgl_init(&renderer,
                                       aligned_storage,
                                       size,
                                       parent,
                                       config);
    }
    sv_dashboard_lvgl_deinit(&renderer);
    valid = valid && renderer == NULL &&
            lv_obj_get_child_count(parent) == child_count;
    free(allocation);
    return valid;
}

int main(int argc, char **argv)
{
    sv_sim_scenario_kind_t scenario_kind = SV_SIM_SCENARIO_MULTI_TASK;
    const char *capture_directory = NULL;
    const char *capture_once_directory = NULL;
    const char *capture_ota_directory = NULL;
    bool markdown_detail=false, plain_reply=false;
    const char *capture_motion_reference_directory = NULL;
    const char *capture_waiting_flow_directory = NULL;
    const char *capture_host_focus_directory = NULL;
    const char *capture_plugin_switcher_directory = NULL;
    const char *capture_copy_directory = NULL;
    const char *capture_token_roll_directory = NULL;
    const char *capture_voice_beam_directory = NULL;
    bool motion_demo = false;
    bool segment1_demo = false;
    bool segment1_manual = false;
    bool segment1_check = false;
    const char *segment1_capture = NULL;
    bool reduced_motion = false;
    for(int i = 1; i < argc; ++i) {
        if(strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout, argv[0]);
            return 0;
        } else if(strcmp(argv[i], "--markdown") == 0) {
            markdown_detail=true;scenario_kind=SV_SIM_SCENARIO_DONE;
            sv_sim_scenario_enable_markdown_demo(6);
        } else if(strcmp(argv[i], "--plain-reply") == 0) {
            plain_reply=true;
        } else if(strcmp(argv[i], "--compact") == 0) {
            /* Accepted for old launchers; main's surrounding layout always wins. */
        } else if(strcmp(argv[i], "--markdown-case") == 0 && i+1<argc) {
            const char *name=argv[++i];unsigned sample=11;
            for(unsigned n=0;n<11;n++)if(!strcmp(name,sv_md_sample_name(n)))sample=n;
            if(sample==11)return 2;
            markdown_detail=true;scenario_kind=SV_SIM_SCENARIO_DONE;
            sv_sim_scenario_enable_markdown_demo(sample);
        } else if(strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) {
            if(!sv_sim_scenario_parse(argv[++i], &scenario_kind)) {
                usage(stderr, argv[0]);
                return 2;
            }
        } else if(strcmp(argv[i], "--capture-dir") == 0 && i + 1 < argc) {
            capture_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-ota-dir") == 0 && i + 1 < argc) {
            capture_ota_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-once-dir") == 0 &&
                  i + 1 < argc) {
            capture_once_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-motion-reference-dir") == 0 &&
                  i + 1 < argc) {
            capture_motion_reference_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-copy-dir") == 0 && i + 1 < argc) {
            capture_copy_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-host-focus-dir") == 0 && i + 1 < argc) {
            capture_host_focus_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-plugin-switcher-dir") == 0 && i + 1 < argc) {
            capture_plugin_switcher_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-waiting-flow-dir") == 0 &&
                  i + 1 < argc) {
            capture_waiting_flow_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-token-roll-dir") == 0 &&
                  i + 1 < argc) {
            capture_token_roll_directory = argv[++i];
        } else if(strcmp(argv[i], "--capture-voice-beam-dir") == 0 && i + 1 < argc) {
            capture_voice_beam_directory = argv[++i];
        } else if(strcmp(argv[i], "--check-segment1") == 0) {
            segment1_check = true;
        } else if(strcmp(argv[i], "--segment1-manual") == 0) {
            segment1_manual = true;
        } else if(strcmp(argv[i], "--segment1-demo") == 0) {
            segment1_demo = true;
        } else if(strcmp(argv[i], "--capture-segment1-dir") == 0 && i + 1 < argc) {
            segment1_capture = argv[++i];
        } else if(strcmp(argv[i], "--reduced-motion") == 0) {
            reduced_motion = true;
        } else if(strcmp(argv[i], "--motion-demo") == 0) {
            motion_demo = true;
            scenario_kind = SV_SIM_SCENARIO_MOTION_REFERENCE;
        } else {
            usage(stderr, argv[0]);
            return 2;
        }
    }
    const unsigned capture_mode_count =
        (capture_directory != NULL) +
        (capture_once_directory != NULL) +
        (capture_ota_directory != NULL) +
        (capture_motion_reference_directory != NULL) +
        (capture_waiting_flow_directory != NULL) +
        (capture_host_focus_directory != NULL) + (capture_copy_directory != NULL) +
        (capture_plugin_switcher_directory != NULL) +
        (capture_token_roll_directory != NULL) + (capture_voice_beam_directory != NULL);
    if(capture_mode_count > 1U || (motion_demo && capture_mode_count > 0U) ||
       ((segment1_manual || segment1_demo || segment1_check || segment1_capture != NULL) && (motion_demo || capture_mode_count > 0U)) ||
       ((unsigned)segment1_manual + (unsigned)segment1_demo + (unsigned)segment1_check + (unsigned)(segment1_capture != NULL) > 1U)) {
        usage(stderr, argv[0]);
        return 2;
    }

    simulator_t simulator = {0};
    simulator.segment1_enabled = segment1_manual || segment1_demo || segment1_check || segment1_capture != NULL;
    if(simulator.segment1_enabled) scenario_kind = SV_SIM_SCENARIO_MOTION_REFERENCE;
    s_simulator = &simulator;
    lv_init();
    simulator.display = lv_sdl_window_create(SV_SCREEN_PANEL_W, SV_SCREEN_H);
    if(simulator.display == NULL) return 1;
    lv_tick_set_cb(controlled_tick);
    lv_sdl_window_set_title(simulator.display, "SlashVibe Shared Dashboard Renderer");
    /* As on the device: the columns behind the cover stay black. */
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lv_sdl_mouse_create();
    lv_sdl_mousewheel_create();

    sv_dashboard_lvgl_config_t config = {
        .markdown_fonts = plain_reply ? (sv_md_fonts_t){0} : sv_dashboard_markdown_fonts(),
        .reduced_motion = reduced_motion,
        .staggered_page_motion = true,
        .fonts = {
            .provider = &space_grotesk_500_26,
            .provider_value = &space_grotesk_700_18,
            .provider_badge = &space_grotesk_700_18,
            .provider_metric = &space_grotesk_700_24,
            .token_value = &space_grotesk_500_64,
            .token_value_medium = &space_grotesk_700_52,
            .token_value_small = &space_grotesk_700_44,
            .status = &space_grotesk_700_24,
            /* As on a device, so Chinese session titles render. */
            .title = sv_ui_font_with_mission_cjk_fallback(&slashvibe_font_space_grotesk_28),
            .title_selected = sv_ui_font_with_mission_cjk_bold_fallback(&space_grotesk_700_28),
            .detail_title = &space_grotesk_700_32,
            /* Keep simulator detail header typography identical to P4. */
            .detail_header = &space_grotesk_500_24,
            .detail_status = &space_grotesk_500_28,
            .detail_meta = &slashvibe_font_geist_regular_20,
            .detail_body = &slashvibe_font_geist_regular_24,
            .detail_step = &slashvibe_font_geist_regular_24,
            .detail_current_step = &space_grotesk_500_24,
            .detail_output = &slashvibe_font_geist_regular_28,
            .detail_history_meta = &slashvibe_font_geist_regular_24,
            .detail_history_body = &slashvibe_font_geist_regular_28,
        },
        .input_cb = handle_semantic_input,
        .input_user_data = &simulator,
        .mission_row_logo = sv_sim_mission_row_logo,
    };
    if(!validate_renderer_lifecycle(lv_screen_active(), &config)) return 1;
    if(!slashvibe_voice_aurora_runtime_init(lv_screen_active())) return 1;
    slashvibe_voice_aurora_runtime_set_motion_enabled(!reduced_motion);
    size_t renderer_storage_size = sv_dashboard_lvgl_storage_size();
    simulator.renderer_storage = calloc(1U, renderer_storage_size);
    if(simulator.renderer_storage == NULL ||
       !sv_dashboard_lvgl_init(&simulator.renderer,
                               simulator.renderer_storage,
                               renderer_storage_size,
                               lv_screen_active(),
                               &config)) return 1;
    if(!sv_sim_plugin_switcher_create(&simulator.plugin_switcher, lv_screen_active(),
                                      reduced_motion)) return 1;
    simulator.plugin_set = SV_SIM_PLUGIN_SET_FOUR;
    sv_sim_plugin_switcher_set_plugins(&simulator.plugin_switcher, simulator.plugin_set,
                                       simulator.now_ms);
    slashvibe_voice_aurora_runtime_prepare(simulator.now_ms);
    const sv_system_boot_config_t boot_config = {.reduced_motion = reduced_motion};
    if(!sv_system_boot_init(&simulator.boot,
                                    lv_layer_top(),
                                    &boot_config)) return 1;
    const sv_system_ota_config_t ota_config = {
        .title_font = sv_ui_font_with_cjk_fallback(&space_grotesk_700_28),
        .status_font = sv_ui_font_with_cjk_fallback(&space_grotesk_500_20),
        .percent_font = &space_grotesk_700_20,
    };
    if(!sv_system_ota_init(&simulator.ota,
                                   lv_layer_top(),
                                   &ota_config)) return 1;

    reset_simulator(&simulator, scenario_kind);
    if(markdown_detail) {
        if(!settle_detail(&simulator, SV_SIM_SCENARIO_DONE)) return 1;
        pump_at(&simulator, simulator.now_ms + 500U);
        pump_at(&simulator, simulator.now_ms + 500U);
        if(!plain_reply && sv_md_memory().live == 0U) return 1;
        if(capture_once_directory != NULL) {
            if(!sv_sim_capture_prepare_directory(capture_once_directory)) return 1;
            char path[1024];
            snprintf(path, sizeof(path), "%s/markdown-detail-top.bmp", capture_once_directory);
            if(!sv_sim_capture_bmp(simulator.display, path, false)) return 1;
            size_t allocations = sv_md_memory().allocations;
            for(unsigned i=0; i<8; i++) {
                (void)apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
                pump_at(&simulator, simulator.now_ms + 250U);
            }
            snprintf(path, sizeof(path), "%s/markdown-detail-scroll.bmp", capture_once_directory);
            if(!sv_sim_capture_bmp(simulator.display, path, false)) return 1;
            if(sv_md_memory().allocations != allocations) return 1;
            if(!apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_BACK)) return 1;
            pump_at(&simulator, simulator.now_ms + 500U);
            pump_at(&simulator, simulator.now_ms + 500U);
            snprintf(path, sizeof(path), "%s/markdown-list-title.bmp", capture_once_directory);
            if(!sv_sim_capture_bmp(simulator.display, path, false)) return 1;
            sv_system_ota_destroy(&simulator.ota);
            sv_system_boot_destroy(&simulator.boot);
            sv_dashboard_lvgl_deinit(&simulator.renderer);
            free(simulator.renderer_storage);
            if(sv_md_memory().live != 0U) return 1;
            printf("Markdown detail: existing page, shared scrolling, no reparse on scroll, teardown PASS\n");
            return 0;
        }
    }


    if(segment1_manual) {
        if(!start_segment1_manual(&simulator)) return 1;
    } else if(motion_demo || simulator.segment1_enabled) {
        start_motion_demo(&simulator);
    }

    if(segment1_capture != NULL || segment1_check) {
        if(segment1_capture != NULL && !sv_sim_capture_prepare_directory(segment1_capture)) return 1;
        uint32_t epoch = simulator.now_ms;
        bool ok = true;
        int32_t detail_exit_y = 0;
        for(uint32_t t = 0; t < (segment1_check ? 28000U : 14000U) && ok; t += 20) {
            simulator.now_ms = epoch + t;
            update_motion_demo(&simulator);
            sv_dashboard_state_t domain_before = simulator.scenario.state;
            pump_at(&simulator, epoch + t);
            if(memcmp(&domain_before, &simulator.scenario.state, sizeof(domain_before)) != 0) {
                fprintf(stderr, "segment1 presentation mutated domain state at %u\n", t);
                ok = false;
                break;
            }
            if(!simulator.motion_demo_enabled) { ok = false; break; }
            if(t % 14000 == 6400 || t % 14000 == 9000) {
                sv_dashboard_lvgl_inspection_t inspection;
                bool at_b = t % 14000 == 9000;
                ok = inspect_renderer(&simulator, &inspection) &&
                    inspection.detail_track_y == -(at_b ?
                        LV_MIN(230, simulator.scenario.state.detail_interaction.document_scroll_max) : 0);
                if(!ok) fprintf(stderr, "segment1 actual document track mismatch at %u: actual=%ld main=%ld scroll=%ld target=%ld\n", t, (long)inspection.detail_track_y, (long)simulator.scenario.state.detail_interaction.document_main_start, (long)simulator.scenario.state.detail_interaction.document_scroll_y, (long)simulator.renderer->staggered_motion.scroll_target);
            }
            if(ok && t % 14000 == 6400) {
                sv_dashboard_lvgl_detail_page_t *p = &simulator.renderer->detail;
                const sv_host_task_t *task = &simulator.scenario.render_state.workspace.tasks[
                    simulator.scenario.render_state.detail_index];
                ok = strcmp(lv_label_get_text(p->waiting_question), task->waiting.question) == 0 &&
                    strcmp(p->working_section_header.title_text, "Waiting") == 0;
                for(uint8_t i = 0; i < task->waiting.option_count && ok; ++i) {
                    ok = strcmp(lv_label_get_text(p->waiting_option[i]), task->waiting.options[i].label) == 0 &&
                        lv_obj_get_style_text_font(p->waiting_option[i], 0) == p->config.body;
                }
                if(!ok) fprintf(stderr, "segment1 changed original content/font\n");
            }
            if(ok && t % 14000 == 9000) {
                const sv_detail_interaction_t *d = &simulator.scenario.state.detail_interaction;
                ok = d->selected_option_index == 1 &&
                    d->document_scroll_y == LV_MIN(230, d->document_scroll_max) && !d->document_has_history;
                if(!ok) fprintf(stderr, "segment1 B/scroll mismatch: index=%u scroll=%ld\n",
                    d->selected_option_index, (long)d->document_scroll_y);
            }
            if(segment1_check && t % 14000 == 9400) {
                for(unsigned step = 0; step < 8; ++step) {
                    (void)apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
                }
            }
            if(segment1_check && t % 14000 == 10200) {
                const sv_detail_interaction_t *d = &simulator.scenario.state.detail_interaction;
                ok = d->page == SV_DETAIL_PAGE_MAIN && !d->document_has_history &&
                    d->document_scroll_y == 0;
                if(!ok) fprintf(stderr, "segment1 hidden History top boundary failed\n");
            }
            if(segment1_check && t % 14000 == 10980) {
                detail_exit_y = lv_obj_get_y(simulator.renderer->detail.track);
            }
            if(segment1_check && (t % 14000 == 11000 || t % 14000 == 11160)) {
                sv_dashboard_lvgl_detail_page_t *p = &simulator.renderer->detail;
                ok = lv_obj_get_y(p->track) == detail_exit_y;
                if(!reduced_motion && t % 14000 == 11160) {
                    lv_opa_t opacity = lv_obj_get_style_opa(p->working_section_header.root, 0);
                    ok = ok && opacity > LV_OPA_TRANSP && opacity < LV_OPA_COVER;
                }
                if(!ok) fprintf(stderr, "segment1 Primary exit jumped or failed to fade\n");
            }
            if(t % 14000 == 13000) ok = simulator.scenario.state.page == SV_DASHBOARD_CORE_PAGE_LIST &&
                simulator.scenario.state.workspace.tasks[2].state == SV_HOST_TASK_RUN;
            if(ok && segment1_capture != NULL) ok = capture_frame(&simulator, segment1_capture, "segment1", t);
        }
        if(ok && segment1_check) {
            /* There should be no flashing during the intermediate round-trip; the callback for the input and recording status is not modified by the animation. */
            ok = apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL);
            pump_at(&simulator, simulator.now_ms + 240);
            int32_t before[10];
            memcpy(before, simulator.renderer->staggered_motion.value, sizeof(before));
            ok = ok && apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
            if(!reduced_motion) ok = ok && memcmp(before, simulator.renderer->staggered_motion.value, sizeof(before)) == 0;
            pump_at(&simulator, simulator.now_ms + 60);
            memcpy(before, simulator.renderer->staggered_motion.value, sizeof(before));
            ok = ok && apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL);
            if(!reduced_motion) ok = ok && memcmp(before, simulator.renderer->staggered_motion.value, sizeof(before)) == 0;
            pump_at(&simulator, simulator.now_ms + 1000);
            ok = ok && simulator.scenario.state.page == SV_DASHBOARD_CORE_PAGE_DETAIL;
            /* The working text scrolling should not end before it is completed. The exit should freeze the actual frame, rather than the target. */
            (void)apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
            pump_at(&simulator, simulator.now_ms + 60);
            int32_t scrolling_y = lv_obj_get_y(simulator.renderer->detail.track);
            ok = ok && apply_semantic_input(&simulator, SV_DASHBOARD_LOCAL_INPUT_BACK);
            pump_at(&simulator, simulator.now_ms + 160);
            ok = ok && lv_obj_get_y(simulator.renderer->detail.track) == scrolling_y;
            if(!reduced_motion) {
                ok = ok && lv_obj_get_style_opa(simulator.renderer->detail.working_section_header.root, 0) < LV_OPA_COVER;
            }
            if(!ok) fprintf(stderr, "Primary mid-scroll exit: before=%ld after=%ld retained=%ld opacity=%u page=%d\n",
                (long)scrolling_y, (long)lv_obj_get_y(simulator.renderer->detail.track),
                (long)simulator.renderer->staggered_motion.presented_scroll_y,
                lv_obj_get_style_opa(simulator.renderer->detail.working_section_header.root, 0),
                simulator.scenario.state.page);
            printf("segment1 original content/font, domain immutability, Primary exit, scroll geometry, rapid reversal: %s\n", ok ? "PASS" : "FAIL");
        }
        if(ok && segment1_check) ok = check_page_motion_regressions(&simulator);
        if(ok && segment1_check) ok = check_shared_motion_lifecycle(&simulator);
        if(ok) ok = check_all_page_motion(&simulator, segment1_capture);
        if(ok && segment1_check) {
            ok = check_waiting_answer_reorder(&simulator);
            printf("Waiting retains choices by answer identity and clears unavailable Other: %s\n",
                   ok ? "PASS" : "FAIL");
        }
        sv_system_ota_destroy(&simulator.ota);
        sv_system_boot_destroy(&simulator.boot);
        sv_dashboard_lvgl_deinit(&simulator.renderer);
        free(simulator.renderer_storage);
        return ok ? 0 : 1;
    }

    if(capture_directory != NULL || capture_once_directory != NULL ||
       capture_ota_directory != NULL ||
       capture_motion_reference_directory != NULL ||
       capture_waiting_flow_directory != NULL ||
       capture_host_focus_directory != NULL ||
       capture_plugin_switcher_directory != NULL ||
       capture_copy_directory != NULL ||
       capture_token_roll_directory != NULL || capture_voice_beam_directory != NULL) {
        bool captured = capture_ota_directory != NULL ?
            sv_sim_capture_prepare_directory(capture_ota_directory) &&
                run_ota_capture_suite(&simulator, capture_ota_directory) :
            capture_voice_beam_directory != NULL ?
            sv_sim_capture_prepare_directory(capture_voice_beam_directory) &&
                run_voice_capture_suite(&simulator, capture_voice_beam_directory) :
            capture_copy_directory != NULL ?
            run_copy_capture(&simulator, capture_copy_directory) :
            capture_host_focus_directory != NULL ?
            run_host_focus_capture(&simulator, capture_host_focus_directory) :
            capture_plugin_switcher_directory != NULL ?
            run_plugin_switcher_capture(&simulator, capture_plugin_switcher_directory,
                                        reduced_motion) :
            capture_waiting_flow_directory != NULL ?
            run_waiting_flow_capture(
                &simulator, capture_waiting_flow_directory) :
            capture_token_roll_directory != NULL ?
            run_token_roll_capture(
                &simulator, capture_token_roll_directory) :
            capture_motion_reference_directory != NULL ?
            run_motion_reference_capture(
                &simulator, capture_motion_reference_directory) :
            capture_once_directory != NULL ?
            sv_sim_capture_prepare_directory(capture_once_directory) &&
                capture_fixture(&simulator,
                                capture_once_directory,
                                scenario_kind) :
            run_capture_suite(&simulator, capture_directory, scenario_kind);
        sv_system_ota_destroy(&simulator.ota);
        sv_system_boot_destroy(&simulator.boot);
        sv_dashboard_lvgl_deinit(&simulator.renderer);
        free(simulator.renderer_storage);
        return captured ? 0 : 1;
    }

    SDL_AddEventWatch(watch_key_down, &simulator);
    uint32_t last_wall_ms = SDL_GetTicks();
    for(;;) {
        uint32_t wall_ms = SDL_GetTicks();
        if(!simulator.paused) simulator.now_ms += wall_ms - last_wall_ms;
        last_wall_ms = wall_ms;
        update_keyboard(&simulator);
        update_motion_demo(&simulator);
        update_host_takeover(&simulator);
        update_scroll_hold(&simulator);
        sv_dashboard_action_t tick = {
            .kind = SV_DASHBOARD_ACTION_TICK,
            .value.now_ms = simulator.now_ms,
        };
        if(simulator.boot.active || simulator.ota.active) {
            tick.kind = SV_DASHBOARD_ACTION_USER_ACTIVITY;
        }
        if(sv_dashboard_reduce(&simulator.scenario.state, &tick)) {
            (void)sv_dashboard_core_present(&simulator.scenario.state,
                                            &simulator.scenario.render_state);
        }
        render_interactive_frame(&simulator);
        SDL_Delay(5U);
    }
}
