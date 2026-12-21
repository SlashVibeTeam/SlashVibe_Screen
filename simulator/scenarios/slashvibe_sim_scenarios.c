#include "slashvibe_sim_scenarios.h"
#include "../markdown/fixtures.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static bool s_markdown_demo_enabled;
static unsigned s_markdown_sample;
void sv_sim_scenario_enable_markdown_demo(unsigned sample) { s_markdown_demo_enabled = true; s_markdown_sample = sample; sv_md_sample_select(sample); }

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0U) return;
    destination[0] = '\0';
    if(source == NULL) return;
    (void)strncpy(destination, source, capacity - 1U);
    destination[capacity - 1U] = '\0';
}

static void apply_waiting_question_morning(sv_host_task_t *task)
{
    if(task == NULL) return;
    task->state = SV_HOST_TASK_INPUT;
    task->waiting = (sv_host_waiting_t) {
        .has_waiting = true,
        .can_open_host_session = true,
        .waiting_id = 2101U,
        .question_type = 1,
        .right_action = 1,
        .question_index = 1,
        .question_total = 3,
        .option_count = 4U,
    };
    copy_text(task->progress_text,
              sizeof(task->progress_text),
              "Choose a morning plan before continuing to the next question.");
    copy_text(task->waiting.question,
              sizeof(task->waiting.question),
              "How would you like to spend the morning?");
    task->waiting.options[0] = (sv_host_waiting_option_t) {
        .option_id = 2111U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Review the proposed schedule",
    };
    task->waiting.options[1] = (sv_host_waiting_option_t) {
        .option_id = 2112U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Head out for errands and groceries",
    };
    task->waiting.options[2] = (sv_host_waiting_option_t) {
        .option_id = 2113U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Have a slow morning at home",
    };
    task->waiting.options[3] = (sv_host_waiting_option_t) {
        .option_id = 2114U,
        .kind = SV_HOST_WAITING_OPTION_OTHER,
        .label = "Other",
    };
}

static void apply_waiting_question_afternoon(sv_host_task_t *task)
{
    if(task == NULL) return;
    task->state = SV_HOST_TASK_INPUT;
    task->waiting = (sv_host_waiting_t) {
        .has_waiting = true,
        .can_open_host_session = true,
        .can_go_back = true,
        .can_skip = true,
        .waiting_id = 2201U,
        .question_type = 2,
        .right_action = 1,
        .question_index = 2,
        .question_total = 3,
        .option_count = 7U,
    };
    copy_text(task->progress_text,
              sizeof(task->progress_text),
              "Choose an afternoon plan, or go back to revise the morning.");
    copy_text(task->waiting.question,
              sizeof(task->waiting.question),
              "What should happen after lunch? Choose every activity that fits. "
              "Think about the time the group wants to spend together and leave room for changes. "
              "You can pick more than one activity, go back to revise the morning plan, or skip this question.");
    task->waiting.options[0] = (sv_host_waiting_option_t) {
        .option_id = 2202U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Continue with focused project time and review the next steps together",
    };
    task->waiting.options[1] = (sv_host_waiting_option_t) {
        .option_id = 2203U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Take a walk and meet friends",
    };
    task->waiting.options[2] = (sv_host_waiting_option_t) {
        .option_id = 2204U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Visit the library",
    };
    task->waiting.options[3] = (sv_host_waiting_option_t) {
        .option_id = 2205U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Stroll through the park",
    };
    task->waiting.options[4] = (sv_host_waiting_option_t) {
        .option_id = 2206U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Take the afternoon off",
    };
    task->waiting.options[5] = (sv_host_waiting_option_t) {
        .option_id = 2207U,
        .kind = SV_HOST_WAITING_OPTION_OTHER,
        .label = "Other",
    };
    task->waiting.options[6] = (sv_host_waiting_option_t) {
        .option_id = 2208U,
        .kind = SV_HOST_WAITING_OPTION_NAVIGATION_BACK,
        .label = "Back",
    };
}

static void apply_waiting_question_evening(sv_host_task_t *task)
{
    task->state = SV_HOST_TASK_INPUT;
    task->waiting = (sv_host_waiting_t) {
        .has_waiting = true,
        .can_open_host_session = true,
        .can_go_back = true,
        .waiting_id = 2301U,
        .question_type = 1,
        .right_action = 2,
        .question_index = 3,
        .question_total = 3,
        .option_count = 3U,
        .options = {
            { .option_id = 2302U, .label = "Have dinner at home" },
            { .option_id = 2303U, .label = "Go out together" },
            { .option_id = 2304U, .kind = SV_HOST_WAITING_OPTION_NAVIGATION_BACK,
              .label = "Back" },
        },
    };
    copy_text(task->progress_text, sizeof(task->progress_text),
              "Choose an evening plan to finish.");
    copy_text(task->waiting.question, sizeof(task->waiting.question),
              "How should we end the day?");
}

static void apply_waiting_completed(sv_host_task_t *task)
{
    if(task == NULL) return;
    task->state = SV_HOST_TASK_RUN;
    memset(&task->waiting, 0, sizeof(task->waiting));
    copy_text(task->progress_text,
              sizeof(task->progress_text),
              "Working through the selected Sunday schedule.");
}

static uint64_t next_snapshot_sequence(uint64_t sequence)
{
    ++sequence;
    return sequence != 0U ? sequence : 1U;
}

static bool consume_waiting_intent(sv_sim_scenario_t *scenario)
{
    if(scenario == NULL || scenario->kind != SV_SIM_SCENARIO_WAITING) {
        return true;
    }

    const sv_dashboard_detail_intent_t intent = scenario->state.detail_intent;
    const bool skip = intent.kind == SV_DASHBOARD_DETAIL_INTENT_SKIP_QUESTION;
    if(intent.kind != SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION && !skip) return true;
    if(scenario->waiting_stage >= SV_SIM_WAITING_COMPLETED) return false;
    sv_app_workspace_t workspace = scenario->state.workspace;
    uint8_t task_index = sv_dashboard_state_task_index(&scenario->state,
                                                       intent.task_id);
    if(task_index >= workspace.count) return false;
    sv_host_task_t *task = &workspace.tasks[task_index];
    if(!task->waiting.has_waiting ||
       task->sequence != intent.snapshot_sequence ||
       task->waiting.waiting_id != intent.waiting_id) {
        return false;
    }

    if(intent.option_kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK) {
        if(!task->waiting.can_go_back || intent.choices || intent.dictation_round) return false;
        --scenario->waiting_stage;
    } else {
        sv_waiting_draft_t *draft = &scenario->waiting_drafts[scenario->waiting_stage];
        if(skip ? !sv_detail_waiting_can_skip(task) :
           !sv_detail_waiting_can_submit(task, &scenario->state.detail_interaction, intent.choices)) {
            return false;
        }
        *draft = (sv_waiting_draft_t) {.choices = intent.choices, .dictation_round = intent.dictation_round};
        if(intent.dictation_round) {
            copy_text(draft->text, sizeof(draft->text), scenario->state.detail_interaction.other_text);
        }
        ++scenario->waiting_stage;
    }

    switch(scenario->waiting_stage) {
    case SV_SIM_WAITING_QUESTION_MORNING:
        apply_waiting_question_morning(task);
        break;
    case SV_SIM_WAITING_QUESTION_AFTERNOON:
        apply_waiting_question_afternoon(task);
        break;
    case SV_SIM_WAITING_QUESTION_EVENING:
        apply_waiting_question_evening(task);
        break;
    case SV_SIM_WAITING_COMPLETED:
        apply_waiting_completed(task);
        break;
    }
    if(scenario->waiting_stage < SV_SIM_WAITING_COMPLETED) {
        task->waiting.draft = scenario->waiting_drafts[scenario->waiting_stage];
    }

    workspace.sequence = next_snapshot_sequence(workspace.sequence);
    workspace.last_update_ms++;
    task->sequence = workspace.sequence;
    sv_dashboard_action_t snapshot = sv_dashboard_action_snapshot(&workspace);
    return sv_dashboard_reduce(&scenario->state, &snapshot);
}

static const slashvibe_working_history_t s_working_history_1 = {
    .count = 1U,
    .messages = {
        "Checked the current task state.",
    },
};

static const slashvibe_working_history_t s_working_history_2 = {
    .count = 2U,
    .messages = {
        "Opened the billing module.",
        "Comparing the updated totals against the saved compatibility fixtures and every existing checkout caller.",
    },
};

static const slashvibe_working_history_t s_working_history_3 = {
    .count = 3U,
    .messages = {
        "Read the invoice service.",
        "Separated the discount calculation from invoice.process while preserving the existing public method signature.",
        "Running focused checks.",
    },
};

static const slashvibe_working_history_t s_working_history_5 = {
    .count = 5U,
    .messages = {
        "Read the invoice service and its tests.",
        "Found the shared discount rules.",
        "Preserved the existing caller contract.",
        "Updated checkout and subscription call sites.",
        "Running the focused billing and regression checks against every saved compatibility fixture.",
    },
};

static const slashvibe_working_history_t s_working_history_8 = {
    .count = 8U,
    .messages = {
        "Read the invoice service and its compatibility tests.",
        "Separated the discount calculation from invoice.process.",
        "Kept the existing method signature for callers.",
        "Running the focused billing and regression checks.",
        "Checked the checkout and subscription call sites.",
        "Compared updated totals against the saved fixtures.",
        "Validated error handling for unavailable discount rules.",
        "Preparing the final compatibility report.",
    },
};

static const slashvibe_working_history_t s_done_history = {
    .count = 3U,
    .messages = {
        "Reviewed the checkout flow and the three inline references.",
        "Moved calculateDiscount into the standalone billing module.",
        "Verified the existing caller contract remains unchanged.",
    },
};

static const slashvibe_prompt_history_t s_prompt_history = {
    .count = 5U,
    .messages = {
        "Inspect the existing billing flow before changing it.",
        "Keep the public interface compatible.",
        "Move the discount rules into their own module.",
        "Update the checkout and subscription callers.",
        "Run the focused compatibility tests and summarize the result.",
    },
};

static const slashvibe_working_items_t s_working_items = {
    .count = 3U,
    .items = {
        {
            .kind = SLASHVIBE_WORKING_ITEM_PLAN,
            .state = SLASHVIBE_WORKING_ITEM_COMPLETED,
            .text = "Separate the discount calculation",
        },
        {
            .kind = SLASHVIBE_WORKING_ITEM_TOOL,
            .state = SLASHVIBE_WORKING_ITEM_COMPLETED,
            .text = "Update checkout and subscription callers",
        },
        {
            .kind = SLASHVIBE_WORKING_ITEM_PROGRESS,
            .state = SLASHVIBE_WORKING_ITEM_ACTIVE,
            .text = "Run focused compatibility tests",
        },
    },
};

static const char s_voice_transcript[] =
    "Please keep the old interface compatible while the billing module is migrated.";

static sv_host_task_t task(uint64_t task_id,
                          sv_host_provider_t provider,
                          sv_host_task_state_t state,
                          const char *title,
                          const char *progress)
{
    sv_host_task_t value = {
        .has_task = true,
        .task_id = task_id,
        .provider = provider,
        .state = state,
        .sequence = task_id,
    };
    copy_text(value.title, sizeof(value.title), title);
    copy_text(value.progress_text, sizeof(value.progress_text), progress);
    return value;
}

static void add_metrics(sv_app_workspace_t *workspace)
{
    workspace->metric_count = 2U;
    workspace->metrics[0] = (sv_app_metric_t) {
        .has_metric = true,
        .token_id = 101U,
        .provider = SV_HOST_PROVIDER_CODEX,
        .billing_kind = SV_APP_TOKEN_BILLING_API_COST,
        .health = SV_APP_TOKEN_HEALTH_HOT,
        .flags = (1U << 3) | (1U << 4),
        .updated_at_ms = 1000U,
        .primary_milli = 284600,
        .secondary_milli = 71600,
        .reset_at_ms = 6481000U,
        .window_seconds = 86400U,
    };
    copy_text(workspace->metrics[0].label,
              sizeof(workspace->metrics[0].label),
              "Codex · USAGE");
    copy_text(workspace->metrics[0].status,
              sizeof(workspace->metrics[0].status),
              "HOT");
    copy_text(workspace->metrics[0].value,
              sizeof(workspace->metrics[0].value),
              "$284.6");
    copy_text(workspace->metrics[0].source,
              sizeof(workspace->metrics[0].source),
              "CCSwitch");
    copy_text(workspace->metrics[0].unit,
              sizeof(workspace->metrics[0].unit),
              "$");

    workspace->metrics[1] = (sv_app_metric_t) {
        .has_metric = true,
        .token_id = 102U,
        .provider = SV_HOST_PROVIDER_CLAUDE,
        .billing_kind = SV_APP_TOKEN_BILLING_SUBSCRIPTION,
        .health = SV_APP_TOKEN_HEALTH_SAFE,
        .flags = (1U << 3) | (1U << 4),
        .updated_at_ms = 1000U,
        .primary_milli = 55000,
        .secondary_milli = 9000,
        .reset_at_ms = 12121000U,
        .window_seconds = 18000U,
    };
    copy_text(workspace->metrics[1].label,
              sizeof(workspace->metrics[1].label),
              "Claude · 5H");
    copy_text(workspace->metrics[1].status,
              sizeof(workspace->metrics[1].status),
              "SAFE");
    copy_text(workspace->metrics[1].value,
              sizeof(workspace->metrics[1].value),
              "55%");
    copy_text(workspace->metrics[1].source,
              sizeof(workspace->metrics[1].source),
              "Usage sync");
    copy_text(workspace->metrics[1].unit,
              sizeof(workspace->metrics[1].unit),
              "%");
}

static sv_app_workspace_t fixture_workspace(sv_sim_scenario_kind_t kind,
                                            sv_host_voice_phase_t voice_phase)
{
    sv_app_workspace_t workspace;
    sv_app_workspace_reset(&workspace, SV_APP_CONNECTION_READY);
    add_metrics(&workspace);

    if(kind == SV_SIM_SCENARIO_EMPTY) return workspace;

    sv_host_task_t fixtures[] = {
        task(1001U, SV_HOST_PROVIDER_CODEX, SV_HOST_TASK_INPUT,
             "Build /audit and /vulnerability checks",
             "Waiting for approval before applying the security patch."),
        task(SV_SIM_MUSE_TASK_ID, SV_HOST_PROVIDER_CODEX_APP, SV_HOST_TASK_CHECK,
             "LLM Reasoning Capabilities Meta",
             "The requested reasoning review is ready."),
        task(1003U, SV_HOST_PROVIDER_CLAUDE, SV_HOST_TASK_RUN,
             "Extract the discount calculation logic",
             "Working through the invoice service and its compatibility tests."),
        task(1004U, SV_HOST_PROVIDER_CODEX, SV_HOST_TASK_ERROR,
             "Pricing page with Stripe",
             "The payment fixture failed during the latest validation run."),
        task(1005U, SV_HOST_PROVIDER_CODEX, SV_HOST_TASK_UNKNOWN,
             "Investigate the unresolved build signal",
             "No authoritative state is available yet."),
        task(1006U, SV_HOST_PROVIDER_CLAUDE, SV_HOST_TASK_IDLE,
             "Write tests for CartService",
             "Session is idle and ready for the next instruction."),
    };
    fixtures[0].working_history = &s_done_history;
    fixtures[1].working_history = &s_done_history;
    fixtures[1].reply_text[0] = '\0';
    copy_text(fixtures[1].reply_text,
              sizeof(fixtures[1].reply_text),
              "The discount module is extracted and the original caller contract remains unchanged.");
    fixtures[2].semantic_detail_lists = true;
    fixtures[2].prompt_history = &s_prompt_history;
    fixtures[2].working_items = &s_working_items;
    fixtures[2].working_history = &s_prompt_history;
    copy_text(fixtures[2].prompt_text,
              sizeof(fixtures[2].prompt_text),
              "Go ahead and migrate the coupon logic too, but keep the old "
              "interface for now - production...");
    copy_text(fixtures[2].reply_text,
              sizeof(fixtures[2].reply_text),
              "The focused billing checks are running against the updated module and its compatibility callers.");
    fixtures[2].elapsed_seconds = 95U;
    fixtures[0].waiting.has_waiting = true;
    fixtures[0].waiting.waiting_id = 2001U;
    fixtures[0].waiting.option_count = 2U;
    copy_text(fixtures[0].waiting.question,
              sizeof(fixtures[0].waiting.question),
              "Apply the proposed security patch?");
    fixtures[0].waiting.options[0] = (sv_host_waiting_option_t) {
        .option_id = 2002U,
        .kind = SV_HOST_WAITING_OPTION_NORMAL,
        .label = "Apply patch",
    };
    fixtures[0].waiting.options[1] = (sv_host_waiting_option_t) {
        .option_id = 2003U,
        .kind = SV_HOST_WAITING_OPTION_OTHER,
        .label = "Review changes",
    };
    if(kind == SV_SIM_SCENARIO_SPEAKING) {
        /* Voice activity is an overlay owned by the host snapshot.  Keep the
         * fixture in Done so the detail surface exercises the production rule
         * that transcript/status content is rendered only there. */
        fixtures[0].state = SV_HOST_TASK_CHECK;
        fixtures[0].voice_phase = voice_phase;
        fixtures[0].voice_transcript = voice_phase != SV_HOST_VOICE_NONE ?
            s_voice_transcript : NULL;
        fixtures[0].working_history = &s_working_history_8;
        copy_text(fixtures[0].reply_text,
                  sizeof(fixtures[0].reply_text),
                  "Voice session is active.");
    }
    uint8_t count = kind == SV_SIM_SCENARIO_ONE_TASK ||
                    kind == SV_SIM_SCENARIO_DONE ||
                    kind == SV_SIM_SCENARIO_LOADING ||
                    kind == SV_SIM_SCENARIO_WORKING_OUTPUT ||
                    kind == SV_SIM_SCENARIO_WAITING ||
                    kind == SV_SIM_SCENARIO_ERROR ||
                    kind == SV_SIM_SCENARIO_IDLE ||
                    kind == SV_SIM_SCENARIO_UNKNOWN ||
                    kind == SV_SIM_SCENARIO_SPEAKING ? 1U :
                    kind == SV_SIM_SCENARIO_WORKING ? 5U :
                    kind == SV_SIM_SCENARIO_LIST ||
                    kind == SV_SIM_SCENARIO_MOTION_REFERENCE ? 4U : 6U;
    if(kind == SV_SIM_SCENARIO_MOTION_REFERENCE) {
        for(uint8_t index = 0U; index < count; ++index) {
            fixtures[index].state = SV_HOST_TASK_RUN;
            fixtures[index].waiting = (sv_host_waiting_t) {0};
        }
        copy_text(fixtures[3].progress_text,
                  sizeof(fixtures[3].progress_text),
                  "Wiring the Stripe checkout page and validating all tiers.");
        fixtures[3].working_history = &s_working_history_3;
        fixtures[3].elapsed_seconds = 185U;
    } else if(kind == SV_SIM_SCENARIO_DONE) {
        fixtures[0].state = SV_HOST_TASK_CHECK;
        fixtures[0].working_history = &s_working_history_8;
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Extract the discount calculation logic");
        copy_text(fixtures[0].reply_text,
                  sizeof(fixtures[0].reply_text),
                  "The discount module was extracted from invoice.process and all three callers now use calculateDiscount().");
        copy_text(fixtures[0].progress_text,
                  sizeof(fixtures[0].progress_text),
                  "Discount module extracted");
        copy_text(fixtures[0].prompt_text,
                  sizeof(fixtures[0].prompt_text),
                  "Go ahead and migrate the coupon logic too, but keep the old interface for now - production...");
        fixtures[0].elapsed_seconds = 95U;
    } else if(kind == SV_SIM_SCENARIO_WORKING) {
        static const char *const titles[] = {
            "History - 1 short item",
            "History - 2 mixed items",
            "History - 3 varied items",
            "History - 5 full page",
            "History - 8 projected items",
        };
        static const slashvibe_working_history_t *const histories[] = {
            &s_working_history_1,
            &s_working_history_2,
            &s_working_history_3,
            &s_working_history_5,
            &s_working_history_8,
        };
        for(uint8_t index = 0U; index < count; ++index) {
            fixtures[index] = task(1101U + index,
                                   SV_HOST_PROVIDER_CODEX,
                                   SV_HOST_TASK_RUN,
                                   titles[index],
                                   "Open detail, then push up from the first section.");
            fixtures[index].working_history = histories[index];
            fixtures[index].elapsed_seconds = 20U + (uint32_t)index * 25U;
        }
    } else if(kind == SV_SIM_SCENARIO_LOADING) {
        fixtures[0].state = SV_HOST_TASK_RUN;
        fixtures[0].working_history = NULL;
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Extract the discount calculation logic");
        copy_text(fixtures[0].progress_text,
                  sizeof(fixtures[0].progress_text),
                  "Working through the next projected step");
        copy_text(fixtures[0].prompt_text,
                  sizeof(fixtures[0].prompt_text),
                  "Go ahead and migrate the coupon logic too, but keep the old "
                  "interface for now - production...");
        fixtures[0].reply_text[0] = '\0';
        fixtures[0].elapsed_seconds = 95U;
    } else if(kind == SV_SIM_SCENARIO_WORKING_OUTPUT) {
        fixtures[0].state = SV_HOST_TASK_RUN;
        fixtures[0].working_history = NULL;
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Extract the discount calculation logic");
        copy_text(fixtures[0].progress_text,
                  sizeof(fixtures[0].progress_text),
                  "Preparing the projected result");
        copy_text(fixtures[0].reply_text,
                  sizeof(fixtures[0].reply_text),
                  "The discount calculation has been isolated from invoice.process while the existing caller contract remains unchanged.");
        fixtures[0].prompt_text[0] = '\0';
        fixtures[0].elapsed_seconds = 95U;
    } else if(kind == SV_SIM_SCENARIO_WAITING) {
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Plan a comfortable Sunday schedule");
        apply_waiting_question_morning(&fixtures[0]);
    } else if(kind == SV_SIM_SCENARIO_ERROR) {
        fixtures[0] = fixtures[3];
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Extract the discount calculation logic");
        copy_text(fixtures[0].progress_text,
                  sizeof(fixtures[0].progress_text),
                  "TypeError: cannot read properties of undefined at calculateDiscount (checkout.ts:42)");
        fixtures[0].elapsed_seconds = 72U;
    } else if(kind == SV_SIM_SCENARIO_IDLE) {
        fixtures[0].state = SV_HOST_TASK_IDLE;
        fixtures[0].working_history = &s_done_history;
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Write tests for CartService");
        copy_text(fixtures[0].progress_text,
                  sizeof(fixtures[0].progress_text),
                  "Session is idle and ready for the next instruction.");
        copy_text(fixtures[0].reply_text,
                  sizeof(fixtures[0].reply_text),
                  "The projected CartService test summary is available for review.");
    } else if(kind == SV_SIM_SCENARIO_UNKNOWN) {
        fixtures[0].state = SV_HOST_TASK_UNKNOWN;
        fixtures[0].working_history = NULL;
        copy_text(fixtures[0].title,
                  sizeof(fixtures[0].title),
                  "Investigate the unresolved build signal");
        copy_text(fixtures[0].progress_text,
                  sizeof(fixtures[0].progress_text),
                  "No authoritative state is available yet.");
        fixtures[0].reply_text[0] = '\0';
    }
    if(s_markdown_demo_enabled && kind == SV_SIM_SCENARIO_DONE) {
        copy_text(fixtures[0].title, sizeof(fixtures[0].title), s_markdown_sample>=6?"Markdown V2":s_markdown_sample==3?"屏幕帧时间对比":s_markdown_sample==4?"Markdown 解析与显示":s_markdown_sample==5?"Codex 回复格式":"Markdown · 中文与 English");
        copy_text(fixtures[0].prompt_text, sizeof(fixtures[0].prompt_text), s_markdown_sample>=6?"English preview":s_markdown_sample==3?"帧耗时测量结果":s_markdown_sample==4?"按原文展示 Markdown 内容":s_markdown_sample==5?"完整原文预览（681 字节）":"请展示中英混排的回复正文。");
        copy_text(fixtures[0].reply_text, sizeof(fixtures[0].reply_text), sv_md_sample(s_markdown_sample));
    }
    (void)sv_app_workspace_set_task_snapshot(&workspace, count, 0U, 1U, 0U);
    for(uint8_t i = 0U; i < count; ++i) {
        (void)sv_app_workspace_set_task(&workspace, i, &fixtures[i]);
    }
    if(kind == SV_SIM_SCENARIO_SPEAKING &&
       voice_phase != SV_HOST_VOICE_NONE) {
        workspace.voice_overlay.present = true;
        workspace.voice_overlay.target_task_id = fixtures[0].task_id;
        workspace.voice_overlay.provider = fixtures[0].provider;
        workspace.voice_overlay.phase = voice_phase;
        workspace.voice_overlay.sequence = workspace.sequence;
        copy_text(workspace.voice_overlay.transcript,
                  sizeof(workspace.voice_overlay.transcript),
                  s_voice_transcript);
    }
    workspace.metric_count = 2U;
    return workspace;
}

const char *sv_sim_scenario_name(sv_sim_scenario_kind_t kind)
{
    switch(kind) {
    case SV_SIM_SCENARIO_EMPTY:
        return "empty";
    case SV_SIM_SCENARIO_LIST:
        return "list";
    case SV_SIM_SCENARIO_ONE_TASK:
        return "one-task";
    case SV_SIM_SCENARIO_MULTI_TASK:
        return "multi-task";
    case SV_SIM_SCENARIO_DONE:
        return "done";
    case SV_SIM_SCENARIO_WORKING:
        return "working";
    case SV_SIM_SCENARIO_LOADING:
        return "loading";
    case SV_SIM_SCENARIO_WORKING_OUTPUT:
        return "working-output";
    case SV_SIM_SCENARIO_WAITING:
        return "waiting";
    case SV_SIM_SCENARIO_ERROR:
        return "error";
    case SV_SIM_SCENARIO_IDLE:
        return "idle";
    case SV_SIM_SCENARIO_UNKNOWN:
        return "unknown";
    case SV_SIM_SCENARIO_SPEAKING:
        return "speaking";
    case SV_SIM_SCENARIO_MOTION_REFERENCE:
        return "motion-reference";
    default:
        return "unknown";
    }
}

bool sv_sim_scenario_parse(const char *text, sv_sim_scenario_kind_t *out_kind)
{
    if(text == NULL || out_kind == NULL) return false;
    for(int kind = SV_SIM_SCENARIO_EMPTY;
        kind <= SV_SIM_SCENARIO_MOTION_REFERENCE;
        ++kind) {
        if(strcmp(text, sv_sim_scenario_name((sv_sim_scenario_kind_t)kind)) == 0) {
            *out_kind = (sv_sim_scenario_kind_t)kind;
            return true;
        }
    }
    return false;
}

void sv_sim_scenario_reset(sv_sim_scenario_t *scenario,
                           sv_sim_scenario_kind_t kind)
{
    if(scenario == NULL) return;
    scenario->kind = kind;
    scenario->waiting_stage = SV_SIM_WAITING_QUESTION_MORNING;
    scenario->voice_phase_override = kind == SV_SIM_SCENARIO_SPEAKING ?
        SV_HOST_VOICE_RECORDING : SV_HOST_VOICE_NONE;
    sv_dashboard_state_init(&scenario->state, SV_APP_CONNECTION_READY);
    scenario->diagnostics_presentation =
        (sv_diagnostics_projection_t) {
            .frame = "59.7 fps / 16.8ms",
            .hostlink = "ready",
            .snapshot = "seq 987654321",
            .rx_activity = "42 frames / 1234ms",
            .errors = "0 parse / 0 crc",
            .firmware = "v1.2.3-sim",
            .revision = 1U,
        };
    sv_app_workspace_t workspace = fixture_workspace(kind,
                                                     scenario->voice_phase_override);
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(&workspace);
    (void)sv_dashboard_reduce(&scenario->state, &action);
    (void)sv_dashboard_core_present(&scenario->state, &scenario->render_state);
}

bool sv_sim_scenario_update_metric(sv_sim_scenario_t *scenario,
                                   uint64_t token_id,
                                   int64_t primary_milli,
                                   int64_t secondary_milli,
                                   sv_app_token_health_t health)
{
    if(scenario == NULL || token_id == 0U) return false;
    sv_app_workspace_t workspace = scenario->state.workspace;
    sv_app_metric_t *target = NULL;
    for(uint8_t index = 0U; index < workspace.metric_count; ++index) {
        if(workspace.metrics[index].has_metric &&
           workspace.metrics[index].token_id == token_id) {
            target = &workspace.metrics[index];
            break;
        }
    }
    if(target == NULL) return false;
    target->primary_milli = primary_milli;
    target->secondary_milli = secondary_milli;
    target->health = health;
    target->updated_at_ms++;
    workspace.sequence = next_snapshot_sequence(workspace.sequence);
    workspace.last_update_ms++;
    sv_dashboard_action_t snapshot = sv_dashboard_action_snapshot(&workspace);
    return sv_dashboard_reduce(&scenario->state, &snapshot) &&
           sv_dashboard_core_present(&scenario->state,
                                     &scenario->render_state);
}

bool sv_sim_scenario_apply_input(sv_sim_scenario_t *scenario,
                                 sv_dashboard_local_input_t input)
{
    return sv_sim_scenario_apply_input_with_bounds(scenario, input, NULL);
}

bool sv_sim_scenario_apply_detail_scroll_delta(
    sv_sim_scenario_t *scenario,
    int32_t delta_y,
    const sv_detail_interaction_bounds_t *detail_bounds)
{
    if(scenario == NULL || scenario->state.page !=
       SV_DASHBOARD_CORE_PAGE_DETAIL || delta_y == 0) {
        return false;
    }
    sv_detail_interaction_bounds_t bounds = detail_bounds != NULL ?
        *detail_bounds : (sv_detail_interaction_bounds_t) {
            .main_scroll_max = 370,
            .question_scroll_max = 370,
            .history_scroll_max = 300,
            .context_scroll_max = 370,
        };
    sv_dashboard_action_t action = sv_dashboard_action_detail_scroll(
        delta_y, bounds);
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state,
                                     &scenario->render_state);
}

bool sv_sim_scenario_apply_input_with_bounds(
    sv_sim_scenario_t *scenario,
    sv_dashboard_local_input_t input,
    const sv_detail_interaction_bounds_t *detail_bounds)
{
    if(scenario == NULL) return false;
    if(scenario->state.page == SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS) {
        if(input != SV_DASHBOARD_LOCAL_INPUT_BACK) return false;
        sv_dashboard_action_t back =
            sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
        if(!sv_dashboard_reduce(&scenario->state, &back)) return false;
        return sv_dashboard_core_present(&scenario->state,
                                         &scenario->render_state);
    }

    if(scenario->state.page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        sv_detail_input_t detail_input;
        switch(input) {
        case SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP:
            detail_input = SV_DETAIL_INPUT_UP;
            break;
        case SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN:
            detail_input = SV_DETAIL_INPUT_DOWN;
            break;
        case SV_DASHBOARD_LOCAL_INPUT_ACTIVATE:
            detail_input = SV_DETAIL_INPUT_ENTER;
            break;
        case SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT:
            detail_input = SV_DETAIL_INPUT_RIGHT;
            break;
        default:
            detail_input = SV_DETAIL_INPUT_UP;
            break;
        }
        if(input != SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP &&
           input != SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN &&
           input != SV_DASHBOARD_LOCAL_INPUT_ACTIVATE &&
           input != SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT) {
            if(input == SV_DASHBOARD_LOCAL_INPUT_BACK) {
                sv_dashboard_action_t back = sv_dashboard_action_simple(
                    SV_DASHBOARD_ACTION_BACK);
                if(!sv_dashboard_reduce(&scenario->state, &back)) return false;
                return sv_dashboard_core_present(&scenario->state,
                                                 &scenario->render_state);
            }
            return false;
        }
        return sv_sim_scenario_apply_detail_input(scenario, detail_input, detail_bounds);
    }

    sv_dashboard_action_t action;
    switch(input) {
    case SV_DASHBOARD_LOCAL_INPUT_FOCUS_PREV:
        action = sv_dashboard_action_list_up(true);
        break;
    case SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT:
        action = scenario->state.token_expanded ?
            sv_dashboard_action_simple(SV_DASHBOARD_ACTION_TOKEN_COLLAPSE) :
            sv_dashboard_action_simple(SV_DASHBOARD_ACTION_FOCUS_NEXT);
        break;
    case SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL:
        action = sv_dashboard_action_simple(SV_DASHBOARD_ACTION_OPEN_DETAIL);
        break;
    case SV_DASHBOARD_LOCAL_INPUT_BACK:
        action = sv_dashboard_action_simple(SV_DASHBOARD_ACTION_BACK);
        break;
    case SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP:
        action = sv_dashboard_action_scroll(-80);
        break;
    case SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN:
        action = sv_dashboard_action_scroll(80);
        break;
    case SV_DASHBOARD_LOCAL_INPUT_ACTIVATE:
    default:
        return false;
    }
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state, &scenario->render_state);
}

bool sv_sim_scenario_apply_detail_input(
    sv_sim_scenario_t *scenario, sv_detail_input_t input,
    const sv_detail_interaction_bounds_t *detail_bounds)
{
    if(scenario == NULL || scenario->state.page != SV_DASHBOARD_CORE_PAGE_DETAIL) return false;
    sv_detail_interaction_bounds_t bounds = detail_bounds != NULL ?
        *detail_bounds : (sv_detail_interaction_bounds_t) {
            .main_scroll_max = 370,
            .question_scroll_max = 370,
            .history_scroll_max = 300,
            .context_scroll_max = 370,
        };
    sv_dashboard_action_t action = sv_dashboard_action_detail_input(input, bounds);
    return sv_dashboard_reduce(&scenario->state, &action) &&
           consume_waiting_intent(scenario) &&
           sv_dashboard_core_present(&scenario->state, &scenario->render_state);
}

bool sv_sim_scenario_set_voice_phase(sv_sim_scenario_t *scenario,
                                     sv_host_voice_phase_t phase)
{
    if(scenario == NULL) return false;
    scenario->voice_phase_override = phase;
    sv_app_workspace_t workspace = scenario->state.workspace;
    const bool capture = phase == SV_HOST_VOICE_RECORDING || phase == SV_HOST_VOICE_LISTENING;
    const bool was_capture = workspace.voice_overlay.present &&
        (workspace.voice_overlay.phase == SV_HOST_VOICE_RECORDING ||
         workspace.voice_overlay.phase == SV_HOST_VOICE_LISTENING);
    if(phase == SV_HOST_VOICE_NONE) {
        workspace.voice_overlay = (sv_app_voice_overlay_t){0};
    } else {
        if(!workspace.voice_overlay.present || (capture && !was_capture)) {
            workspace.voice_overlay = (sv_app_voice_overlay_t){0};
            if(scenario->state.page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
                uint8_t index = sv_dashboard_state_detail_index(&scenario->state);
                if(index >= workspace.count) return false;
                workspace.voice_overlay.target_task_id = workspace.tasks[index].task_id;
                workspace.voice_overlay.provider = workspace.tasks[index].provider;
            }
            /* List capture is global, including an empty list, as on P4. */
        }
        workspace.voice_overlay.present = true;
        workspace.voice_overlay.phase = phase;
        workspace.voice_overlay.sequence = workspace.sequence;
        copy_text(workspace.voice_overlay.transcript,
            sizeof(workspace.voice_overlay.transcript), s_voice_transcript);
    }
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state,
                                     &scenario->render_state);
}

bool sv_sim_scenario_set_task_title(sv_sim_scenario_t *scenario, uint8_t index,
                                    const char *title)
{
    if(scenario == NULL || title == NULL || index >= scenario->state.workspace.count) {
        return false;
    }
    sv_app_workspace_t workspace = scenario->state.workspace;
    copy_text(workspace.tasks[index].title, sizeof(workspace.tasks[index].title), title);
    workspace.sequence++;
    workspace.last_update_ms++;
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state, &scenario->render_state);
}

bool sv_sim_scenario_cycle_task_state(sv_sim_scenario_t *scenario)
{
    if(scenario == NULL || scenario->state.workspace.count == 0U) return false;
    uint8_t index = scenario->state.page == SV_DASHBOARD_CORE_PAGE_DETAIL ?
        sv_dashboard_state_detail_index(&scenario->state) :
        sv_dashboard_state_focus_index(&scenario->state);
    if(index >= scenario->state.workspace.count) return false;

    sv_app_workspace_t workspace = scenario->state.workspace;
    sv_host_task_t *task = &workspace.tasks[index];
    switch(task->state) {
    case SV_HOST_TASK_RUN: task->state = SV_HOST_TASK_CHECK; break;
    case SV_HOST_TASK_CHECK:
        task->state = SV_HOST_TASK_INPUT;
        task->waiting.has_waiting = true;
        task->waiting.waiting_id = task->task_id + 10000U;
        task->waiting.option_count = 2U;
        copy_text(task->waiting.question,
                  sizeof(task->waiting.question),
                  "How would you like this task to continue?");
        task->waiting.options[0] = (sv_host_waiting_option_t) {
            .option_id = task->waiting.waiting_id + 1U,
            .kind = SV_HOST_WAITING_OPTION_NORMAL,
            .label = "Continue with the proposed plan",
        };
        task->waiting.options[1] = (sv_host_waiting_option_t) {
            .option_id = task->waiting.waiting_id + 2U,
            .kind = SV_HOST_WAITING_OPTION_OTHER,
            .label = "Review the task on Mac",
        };
        break;
    case SV_HOST_TASK_INPUT: task->state = SV_HOST_TASK_ERROR; break;
    case SV_HOST_TASK_ERROR:
    default: task->state = SV_HOST_TASK_RUN; break;
    }
    workspace.sequence++;
    workspace.last_update_ms++;
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state,
                                     &scenario->render_state);
}

/* The Host mock in Attachment Fragment 1: Only returns a snapshot, and the business is not advanced by animation callbacks. */
bool sv_sim_scenario_segment1_waiting(sv_sim_scenario_t *scenario, bool waiting)
{
    if(scenario == NULL || scenario->kind != SV_SIM_SCENARIO_MOTION_REFERENCE) return false;
    sv_app_workspace_t workspace = scenario->state.workspace;
    uint8_t index = sv_dashboard_state_task_index(&scenario->state, 1003U);
    if(index >= workspace.count) return false;
    sv_host_task_t *task = &workspace.tasks[index];
    task->state = waiting ? SV_HOST_TASK_INPUT : SV_HOST_TASK_RUN;
    task->waiting = (sv_host_waiting_t){0};
    if(waiting) {
        /* Reuse the existing Waiting fixture from the voice beam branch, without introducing any text in HTML. */
        apply_waiting_question_morning(task);
    }
    workspace.sequence = next_snapshot_sequence(workspace.sequence);
    task->sequence = workspace.sequence;
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(&workspace);
    return sv_dashboard_reduce(&scenario->state, &action) &&
        sv_dashboard_core_present(&scenario->state, &scenario->render_state);
}

bool sv_sim_scenario_complete_reference_task(sv_sim_scenario_t *scenario)
{
    if(scenario == NULL ||
       scenario->kind != SV_SIM_SCENARIO_MOTION_REFERENCE) {
        return false;
    }
    uint8_t index = sv_dashboard_state_task_index(&scenario->state, 1004U);
    if(index >= scenario->state.workspace.count) return false;

    sv_app_workspace_t workspace = scenario->state.workspace;
    sv_host_task_t *task = &workspace.tasks[index];
    task->state = SV_HOST_TASK_CHECK;
    task->waiting = (sv_host_waiting_t) {0};
    task->working_history = &s_done_history;
    task->elapsed_seconds = 190U;
    copy_text(task->progress_text,
              sizeof(task->progress_text),
              "Pricing page wired to Stripe");
    copy_text(task->reply_text,
              sizeof(task->reply_text),
              "The three-tier checkout page now uses Stripe prices and all focused validation checks pass.");
    workspace.sequence = next_snapshot_sequence(workspace.sequence);
    workspace.last_update_ms++;
    task->sequence = workspace.sequence;
    sv_dashboard_action_t action = sv_dashboard_action_snapshot(&workspace);
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state,
                                     &scenario->render_state);
}

bool sv_sim_scenario_open_diagnostics(sv_sim_scenario_t *scenario)
{
    if(scenario == NULL) return false;
    sv_dashboard_action_t action =
        sv_dashboard_action_set_page(SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS);
    if(!sv_dashboard_reduce(&scenario->state, &action)) return false;
    return sv_dashboard_core_present(&scenario->state,
                                     &scenario->render_state);
}

const sv_dashboard_render_state_t *sv_sim_scenario_render_state(
    const sv_sim_scenario_t *scenario)
{
    return scenario != NULL ? &scenario->render_state : NULL;
}

const sv_diagnostics_projection_t *
sv_sim_scenario_diagnostics_presentation(const sv_sim_scenario_t *scenario)
{
    return scenario != NULL ? &scenario->diagnostics_presentation : NULL;
}
