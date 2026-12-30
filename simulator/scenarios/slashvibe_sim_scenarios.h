#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_dashboard_action.h"
#include "slashvibe_dashboard_core_presenter.h"
#include "slashvibe_dashboard_local_input.h"
#include "slashvibe_diagnostics_projection.h"

enum {
    SV_SIM_MUSE_TASK_ID = 1002U,
};

typedef enum {
    SV_SIM_SCENARIO_EMPTY = 0,
    SV_SIM_SCENARIO_LIST,
    SV_SIM_SCENARIO_ONE_TASK,
    SV_SIM_SCENARIO_MULTI_TASK,
    SV_SIM_SCENARIO_DONE,
    SV_SIM_SCENARIO_WORKING,
    SV_SIM_SCENARIO_LOADING,
    SV_SIM_SCENARIO_WORKING_OUTPUT,
    SV_SIM_SCENARIO_WAITING,
    SV_SIM_SCENARIO_ERROR,
    SV_SIM_SCENARIO_IDLE,
    SV_SIM_SCENARIO_UNKNOWN,
    SV_SIM_SCENARIO_SPEAKING,
    SV_SIM_SCENARIO_MOTION_REFERENCE,
} sv_sim_scenario_kind_t;

typedef enum {
    SV_SIM_WAITING_QUESTION_MORNING = 0,
    SV_SIM_WAITING_QUESTION_AFTERNOON,
    SV_SIM_WAITING_QUESTION_EVENING,
    SV_SIM_WAITING_COMPLETED,
} sv_sim_waiting_stage_t;

typedef struct {
    sv_dashboard_state_t state;
    sv_dashboard_render_state_t render_state;
    sv_diagnostics_projection_t diagnostics_presentation;
    sv_sim_scenario_kind_t kind;
    sv_host_voice_phase_t voice_phase_override;
    sv_sim_waiting_stage_t waiting_stage;
    sv_waiting_draft_t waiting_drafts[SV_SIM_WAITING_COMPLETED];
} sv_sim_scenario_t;

const char *sv_sim_scenario_name(sv_sim_scenario_kind_t kind);
bool sv_sim_scenario_parse(const char *text, sv_sim_scenario_kind_t *out_kind);
void sv_sim_scenario_reset(sv_sim_scenario_t *scenario,
                           sv_sim_scenario_kind_t kind);
bool sv_sim_scenario_apply_input(sv_sim_scenario_t *scenario,
                                 sv_dashboard_local_input_t input);
bool sv_sim_scenario_apply_input_with_bounds(
    sv_sim_scenario_t *scenario,
    sv_dashboard_local_input_t input,
    const sv_detail_interaction_bounds_t *detail_bounds);
bool sv_sim_scenario_apply_detail_scroll_delta(
    sv_sim_scenario_t *scenario,
    int32_t delta_y,
    const sv_detail_interaction_bounds_t *detail_bounds);
bool sv_sim_scenario_apply_detail_input(
    sv_sim_scenario_t *scenario, sv_detail_input_t input,
    const sv_detail_interaction_bounds_t *detail_bounds);
bool sv_sim_scenario_set_voice_phase(sv_sim_scenario_t *scenario,
                                     sv_host_voice_phase_t phase);
bool sv_sim_scenario_cycle_task_state(sv_sim_scenario_t *scenario);
/* Renames task index through a snapshot, as the Mac would. */
bool sv_sim_scenario_set_task_title(sv_sim_scenario_t *scenario, uint8_t index,
                                    const char *title);
bool sv_sim_scenario_segment1_waiting(sv_sim_scenario_t *scenario, bool waiting);
bool sv_sim_scenario_complete_reference_task(sv_sim_scenario_t *scenario);
bool sv_sim_scenario_update_metric(sv_sim_scenario_t *scenario,
                                   uint64_t token_id,
                                   int64_t primary_milli,
                                   int64_t secondary_milli,
                                   sv_app_token_health_t health);
bool sv_sim_scenario_open_diagnostics(sv_sim_scenario_t *scenario);
const sv_dashboard_render_state_t *sv_sim_scenario_render_state(
    const sv_sim_scenario_t *scenario);
const sv_diagnostics_projection_t *
sv_sim_scenario_diagnostics_presentation(const sv_sim_scenario_t *scenario);

void sv_sim_scenario_enable_markdown_demo(unsigned sample);
