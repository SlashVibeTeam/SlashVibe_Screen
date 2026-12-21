#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_working_history.h"
#include "slashvibe_reply_limits.h"
#include "sv_host_task_record.h"
#include "slashvibe_task_catalog.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_APP_MAX_TASKS 8
#define SLASHVIBE_APP_MAX_METRICS 2
#define SV_APP_VOICE_TRANSCRIPT_MAX 1024

typedef enum {
    SV_APP_CONNECTION_DISCONNECTED = 0,
    SV_APP_CONNECTION_NO_AGENT,
    SV_APP_CONNECTION_READY,
} sv_app_connection_t;

/* Computer named in Screen copy. Mac is the default until the host reports
 * another platform. */
typedef enum {
    SV_APP_HOST_PLATFORM_MAC = 0,
    SV_APP_HOST_PLATFORM_WINDOWS,
} sv_app_host_platform_t;


typedef struct {
    bool present;
    uint64_t target_task_id;
    sv_host_provider_t provider;
    sv_host_voice_phase_t phase;
    uint32_t elapsed_seconds;
    uint64_t sequence;
    uint32_t last_update_ms;
    char transcript[SV_APP_VOICE_TRANSCRIPT_MAX + 1U];
} sv_app_voice_overlay_t;

typedef enum {
    SV_APP_TOKEN_BILLING_UNKNOWN = 0,
    SV_APP_TOKEN_BILLING_API_COST,
    SV_APP_TOKEN_BILLING_SUBSCRIPTION,
    SV_APP_TOKEN_BILLING_TOKEN_USAGE,
} sv_app_token_billing_kind_t;

typedef enum {
    SV_APP_TOKEN_HEALTH_UNKNOWN = 0,
    SV_APP_TOKEN_HEALTH_SAFE,
    SV_APP_TOKEN_HEALTH_HOT,
    SV_APP_TOKEN_HEALTH_STALE,
    SV_APP_TOKEN_HEALTH_ERROR,
} sv_app_token_health_t;


typedef struct {
    bool has_metric;
    uint64_t token_id;
    sv_host_provider_t provider;
    sv_host_task_state_t state;
    sv_app_token_billing_kind_t billing_kind;
    sv_app_token_health_t health;
    uint8_t flags;
    uint64_t updated_at_ms;
    int64_t collapsed_milli;
    int64_t primary_milli;
    int64_t secondary_milli;
    int64_t daily_limit_milli;
    int64_t monthly_limit_milli;
    uint64_t reset_at_ms;
    uint32_t window_seconds;
    char label[40];
    char status[17];
    char value[17];
    char unit[16];
    char source[32];
} sv_app_metric_t;

typedef struct {
    sv_app_connection_t connection;
    bool has_tasks;
    uint8_t count;
    uint8_t metric_count;
    uint8_t selected_index;
    uint16_t metric_flags;
    uint8_t metric_selected_index;
    uint64_t sequence;
    uint32_t last_update_ms;
    sv_app_voice_overlay_t voice_overlay;
    sv_app_metric_t metrics[SLASHVIBE_APP_MAX_METRICS];
    sv_host_task_t tasks[SLASHVIBE_APP_MAX_TASKS];
    sv_task_catalog_t task_catalog;
} sv_app_workspace_t;

void sv_app_workspace_reset(sv_app_workspace_t *workspace, sv_app_connection_t connection);
bool sv_app_workspace_has_tasks(const sv_app_workspace_t *workspace);
uint8_t sv_app_workspace_count(const sv_app_workspace_t *workspace);
uint8_t sv_app_workspace_selected_index(const sv_app_workspace_t *workspace);
const sv_host_task_t *sv_app_workspace_task_at(const sv_app_workspace_t *workspace,
                                              uint8_t index);
bool sv_app_workspace_set_task(sv_app_workspace_t *workspace,
                               uint8_t index,
                               const sv_host_task_t *task);
uint8_t sv_app_workspace_set_task_snapshot(sv_app_workspace_t *workspace,
                                           uint8_t count,
                                           uint8_t selected_index,
                                           uint64_t sequence,
                                           uint32_t last_update_ms);
uint8_t sv_app_workspace_metric_count(const sv_app_workspace_t *workspace);
const sv_app_metric_t *sv_app_workspace_metric_at(const sv_app_workspace_t *workspace,
                                                  uint8_t index);
const char *sv_app_connection_status_text(sv_app_connection_t connection);
const char *sv_app_provider_name(sv_host_provider_t provider);
const char *sv_app_host_platform_name(sv_app_host_platform_t platform);
const char *sv_app_task_state_name(sv_host_task_state_t state);

#ifdef __cplusplus
}
#endif
