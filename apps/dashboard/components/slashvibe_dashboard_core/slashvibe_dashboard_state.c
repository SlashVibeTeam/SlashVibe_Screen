#include "slashvibe_dashboard_state.h"
#include "slashvibe_task_attention.h"

#include <stddef.h>
#include <string.h>

#define SV_DASHBOARD_INDEX_NONE UINT8_MAX

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0U) return;
    if(source == NULL) {
        destination[0] = '\0';
        return;
    }
    size_t length = 0U;
    while(length + 1U < capacity && source[length] != '\0') ++length;
    memcpy(destination, source, length);
    destination[length] = '\0';
}

void sv_dashboard_state_init(sv_dashboard_state_t *state,
                             sv_app_connection_t connection)
{
    if(state == NULL) return;
    memset(state, 0, sizeof(*state));
    sv_app_workspace_reset(&state->workspace, connection);
    state->page = SV_DASHBOARD_CORE_PAGE_LIST;
    sv_detail_interaction_init(&state->detail_interaction, false, 0U, 0U);
}

static uint8_t task_position(const sv_dashboard_state_t *state, uint8_t index)
{
    uint64_t id = state->workspace.tasks[index].task_id;
    if(state->workspace.task_catalog.count > 0U) {
        for(uint8_t i = 0U; i < state->workspace.task_catalog.count &&
            i < SLASHVIBE_TASK_CATALOG_CAPACITY; ++i) {
            if(state->workspace.task_catalog.entries[i].task_id == id) return i;
        }
        return UINT8_MAX;
    }
    return sv_task_recency_index(&state->local_recency, id);
}

void sv_dashboard_state_sort_tasks(sv_dashboard_state_t *state)
{
    if(state == NULL) return;
    uint8_t count = sv_app_workspace_count(&state->workspace);
    for(uint8_t i = 1U; i < count; ++i) {
        uint8_t current = i;
        while(current > 0U) {
            uint8_t previous = current - 1U;
            if(task_position(state, previous) <= task_position(state, current)) break;
            /* Documents remain in their owned buffers. Swap the task records
             * (including pointers) without a large temporary on the UI stack. */
            unsigned char *left = (unsigned char *)&state->workspace.tasks[previous];
            unsigned char *right = (unsigned char *)&state->workspace.tasks[current];
            for(size_t byte = 0U; byte < sizeof(sv_host_task_t); ++byte) {
                unsigned char value = left[byte];
                left[byte] = right[byte];
                right[byte] = value;
            }
            uint64_t version = state->attention_versions[previous];
            state->attention_versions[previous] = state->attention_versions[current];
            state->attention_versions[current] = version;
            version = state->attention_queue_versions[previous];
            state->attention_queue_versions[previous] = state->attention_queue_versions[current];
            state->attention_queue_versions[current] = version;
            bool viewed = state->attention_viewed[previous];
            state->attention_viewed[previous] = state->attention_viewed[current];
            state->attention_viewed[current] = viewed;
            uint8_t read_rank = state->attention_read_rank[previous];
            state->attention_read_rank[previous] = state->attention_read_rank[current];
            state->attention_read_rank[current] = read_rank;
            uint8_t source_index = state->task_source_index[previous];
            state->task_source_index[previous] = state->task_source_index[current];
            state->task_source_index[current] = source_index;
            if(state->workspace.selected_index == previous) {
                state->workspace.selected_index = current;
            } else if(state->workspace.selected_index == current) {
                state->workspace.selected_index = previous;
            }
            current = previous;
        }
    }
}

const sv_host_task_t *sv_dashboard_state_source_task_at(
    const sv_dashboard_state_t *state, uint8_t source_index)
{
    if(state == NULL) return NULL;
    uint8_t count = sv_app_workspace_count(&state->workspace);
    for(uint8_t i = 0U; i < count; ++i) {
        if(state->task_source_index[i] == source_index) return &state->workspace.tasks[i];
    }
    return NULL;
}


static uint8_t attention_record_index(const sv_dashboard_state_t *state, uint64_t task_id)
{
    for(uint8_t i = 0U; i < state->attention_record_count; ++i) {
        if(state->attention_records[i].task_id == task_id) return i;
    }
    return UINT8_MAX;
}

static uint8_t attention_group(sv_host_task_state_t task_state)
{
    if(task_state == SV_HOST_TASK_INPUT || task_state == SV_HOST_TASK_APPROVE) return 1U;
    return task_state == SV_HOST_TASK_CHECK ? 2U : 0U;
}

static void sync_attention_records(sv_dashboard_state_t *state, const sv_app_workspace_t *workspace)
{
    sv_dashboard_attention_record_t retained[SLASHVIBE_TASK_CATALOG_CAPACITY] = {0};
    uint64_t queue_versions[SLASHVIBE_TASK_CATALOG_CAPACITY] = {0};
    uint8_t count = workspace != NULL && workspace->connection == SV_APP_CONNECTION_READY ?
        workspace->task_catalog.count : 0U;
    if(count > SLASHVIBE_TASK_CATALOG_CAPACITY) count = 0U;
    for(uint8_t i = 0U; i < count; ++i) {
        const sv_task_catalog_entry_t *entry = &workspace->task_catalog.entries[i];
        retained[i].task_id = entry->task_id;
        retained[i].attention_version = entry->attention_version;
        /* Baseline read markers come from actual HostLink connection handling,
         * never inferred from a transaction epoch used for resynchronization. */
        retained[i].read_rank = entry->read_rank;
        queue_versions[i] = entry->attention_version;
        uint8_t previous = attention_record_index(state, entry->task_id);
        if(previous != UINT8_MAX && entry->attention_version != 0U &&
           state->attention_records[previous].attention_version == entry->attention_version &&
           state->attention_records[previous].read_rank != 0U) {
            retained[i].read_rank = state->attention_records[previous].read_rank;
        }
        /* Completing the body of a queued unread notification preserves its order. New content after the notification is read
         * or re-entry into the attention state queues the notification with a new attention_version. */
        uint8_t group = attention_group((sv_host_task_state_t)entry->state);
        if(previous != UINT8_MAX && group != 0U && retained[i].read_rank == 0U &&
           state->attention_records[previous].read_rank == 0U &&
           group == attention_group((sv_host_task_state_t)
               state->workspace.task_catalog.entries[previous].state)) {
            queue_versions[i] = state->catalog_queue_versions[previous];
        }
    }
    memcpy(state->attention_records, retained, sizeof(retained));
    memcpy(state->catalog_queue_versions, queue_versions, sizeof(queue_versions));
    state->attention_record_count = count;
}

void sv_dashboard_state_mark_attention_read(sv_dashboard_state_t *state, uint8_t index)
{
    if(state == NULL || index >= sv_app_workspace_count(&state->workspace)) return;
    uint8_t previous_rank[SLASHVIBE_TASK_CATALOG_CAPACITY] = {0};
    uint8_t count = state->attention_record_count;
    uint8_t target = attention_record_index(state, state->workspace.tasks[index].task_id);
    bool global = count > 0U && target != UINT8_MAX;
    if(!global) { count = SLASHVIBE_APP_MAX_TASKS; target = index; }
    for(uint8_t i = 0U; i < count; ++i) {
        previous_rank[i] = global ? state->attention_records[i].read_rank : state->attention_read_rank[i];
    }
    for(uint8_t i = 0U; i < count; ++i) {
        uint8_t rank = 0U;
        if(i == target) rank = 1U;
        else if(previous_rank[i] != 0U) {
            rank = 2U;
            for(uint8_t j = 0U; j < count; ++j) {
                if(j != target && previous_rank[j] > 0U && previous_rank[j] < previous_rank[i]) ++rank;
            }
        }
        if(global) state->attention_records[i].read_rank = rank;
        else state->attention_read_rank[i] = rank;
    }
    if(global) {
        for(uint8_t i = 0U; i < sv_app_workspace_count(&state->workspace); ++i) {
            uint8_t record = attention_record_index(state, state->workspace.tasks[i].task_id);
            state->attention_read_rank[i] = record != UINT8_MAX ? state->attention_records[record].read_rank : 0U;
            state->attention_viewed[i] = state->attention_read_rank[i] != 0U;
        }
    } else {
        state->attention_viewed[index] = true;
    }
}

bool sv_dashboard_state_has_unread_attention(const sv_dashboard_state_t *state,
                                            uint64_t task_id)
{
    if(state == NULL || task_id == 0U) return false;
    sv_host_task_state_t task_state;
    if(state->attention_record_count > 0U) {
        uint8_t record = attention_record_index(state, task_id);
        if(record == UINT8_MAX || state->attention_records[record].read_rank != 0U) return false;
        uint8_t index = 0U;
        while(index < state->workspace.task_catalog.count &&
              state->workspace.task_catalog.entries[index].task_id != task_id) ++index;
        if(index == state->workspace.task_catalog.count) return false;
        task_state = (sv_host_task_state_t)state->workspace.task_catalog.entries[index].state;
    } else {
        uint8_t index = sv_dashboard_state_task_index(state, task_id);
        if(index == UINT8_MAX || state->attention_viewed[index]) return false;
        task_state = state->workspace.tasks[index].state;
    }
    return task_state == SV_HOST_TASK_CHECK || task_state == SV_HOST_TASK_INPUT ||
           task_state == SV_HOST_TASK_APPROVE;
}

uint64_t sv_dashboard_state_first_unread(const sv_dashboard_state_t *state,
                                        sv_host_task_state_t group)
{
    if(state == NULL) return 0U;
    bool waiting = group == SV_HOST_TASK_INPUT || group == SV_HOST_TASK_APPROVE;
    uint8_t count = state->attention_record_count > 0U ? state->workspace.task_catalog.count :
        sv_app_workspace_count(&state->workspace);
    uint64_t first = 0U, first_version = UINT64_MAX;
    for(uint8_t i = 0U; i < count; ++i) {
        bool global = state->attention_record_count > 0U;
        uint64_t id = global ? state->workspace.task_catalog.entries[i].task_id : state->workspace.tasks[i].task_id;
        sv_host_task_state_t task_state = global ? (sv_host_task_state_t)state->workspace.task_catalog.entries[i].state :
            state->workspace.tasks[i].state;
        bool same_group = waiting ? (task_state == SV_HOST_TASK_INPUT || task_state == SV_HOST_TASK_APPROVE) :
            task_state == SV_HOST_TASK_CHECK;
        uint8_t record = global ? attention_record_index(state, id) : UINT8_MAX;
        bool read = global ? (record != UINT8_MAX && state->attention_records[record].read_rank != 0U) :
            state->attention_viewed[i];
        uint64_t version = global ? (record != UINT8_MAX ? state->catalog_queue_versions[record] :
            state->workspace.task_catalog.entries[i].attention_version) : state->attention_queue_versions[i];
        if(same_group && !read && (first == 0U || version < first_version)) {
            first = id;
            first_version = version;
        }
    }
    return first;
}

uint64_t sv_dashboard_state_attention_version(const sv_dashboard_state_t *state, uint64_t task_id)
{
    uint8_t record = attention_record_index(state, task_id);
    if(record != UINT8_MAX) return state->attention_records[record].attention_version;
    uint8_t index = sv_dashboard_state_task_index(state, task_id);
    return index != UINT8_MAX ? state->attention_versions[index] : 0U;
}

void sv_dashboard_state_copy_workspace(sv_dashboard_state_t *state,
                                       const sv_app_workspace_t *workspace)
{
    if(state == NULL) return;
    state->return_focus_task_id = 0U;
    uint64_t versions[SLASHVIBE_APP_MAX_TASKS] = {0};
    uint64_t queue_versions[SLASHVIBE_APP_MAX_TASKS] = {0};
    uint64_t ids[SLASHVIBE_APP_MAX_TASKS] = {0};
    bool activated[SLASHVIBE_APP_MAX_TASKS] = {false};
    uint8_t incoming = sv_app_workspace_count(workspace);
    for(uint8_t i = 0U; i < incoming; ++i) {
        const sv_host_task_t *task = &workspace->tasks[i];
        ids[i] = task->task_id;
        uint8_t old = sv_dashboard_state_task_index(state, task->task_id);
        if(old != UINT8_MAX) {
            activated[i] = sv_task_prompt_changed(&state->workspace.tasks[old], task);
            if(sv_host_task_attention_content_equal(&state->workspace.tasks[old], task)) {
                versions[i] = state->attention_versions[old];
            }
        }
        if(versions[i] == 0U) versions[i] = ++state->local_attention_sequence;
        queue_versions[i] = versions[i];
        uint8_t group = attention_group(task->state);
        if(old != UINT8_MAX && group != 0U && !state->attention_viewed[old] &&
           group == attention_group(state->workspace.tasks[old].state)) {
            queue_versions[i] = state->attention_queue_versions[old];
        }
    }
    if(workspace != NULL && workspace->connection == SV_APP_CONNECTION_READY &&
       workspace->task_catalog.count == 0U) {
        /* The Legacy window does not have a global catalog, and page switching does not trigger the activation of a new task. */
        if(state->pending_focus_task_id != 0U || state->workspace.task_catalog.count > 0U) {
            memset(&state->local_recency, 0, sizeof(state->local_recency));
        }
        sv_task_recency_sync(&state->local_recency, ids, activated, incoming);
    }
    sync_attention_records(state, workspace);
    bool attention_viewed[SLASHVIBE_APP_MAX_TASKS] = {false};
    uint8_t read_rank[SLASHVIBE_APP_MAX_TASKS] = {0};
    uint8_t incoming_count = sv_app_workspace_count(workspace);
    for(uint8_t i = 0U; i < incoming_count; ++i) {
        const sv_host_task_t *incoming = &workspace->tasks[i];
        if(state->attention_record_count > 0U) {
            uint8_t record = attention_record_index(state, incoming->task_id);
            read_rank[i] = record != UINT8_MAX ? state->attention_records[record].read_rank : 0U;
            attention_viewed[i] = read_rank[i] != 0U;
            continue;
        }
        uint8_t previous = sv_dashboard_state_task_index(state, incoming->task_id);
        if(previous == SV_DASHBOARD_INDEX_NONE ||
           !state->attention_viewed[previous]) continue;
        const sv_host_task_t *old = &state->workspace.tasks[previous];
        /* Snapshot sequence and elapsed time also change on routine refreshes.
         * New results/questions/options or state transitions rearm attention. */
        attention_viewed[i] = sv_host_task_attention_content_equal(old, incoming);
        if(attention_viewed[i]) read_rank[i] = state->attention_read_rank[previous];
    }
    memcpy(state->attention_versions, versions, sizeof(versions));
    memcpy(state->attention_queue_versions, queue_versions, sizeof(queue_versions));
    memcpy(state->attention_viewed, attention_viewed, sizeof(attention_viewed));
    memcpy(state->attention_read_rank, read_rank, sizeof(read_rank));
    memset(state->voice_transcripts, 0, sizeof(state->voice_transcripts));
    memset(state->working_histories, 0, sizeof(state->working_histories));
    memset(state->working_items, 0, sizeof(state->working_items));
    if(workspace == NULL) {
        sv_app_workspace_reset(&state->workspace,
                               SV_APP_CONNECTION_DISCONNECTED);
        return;
    }

    state->workspace = *workspace;
    uint8_t count = sv_app_workspace_count(&state->workspace);
    for(uint8_t i = 0; i < count; ++i) {
        state->task_source_index[i] = i;
        const sv_host_task_t *source_task = &workspace->tasks[i];
        sv_host_task_t *owned_task = &state->workspace.tasks[i];
        if(source_task->voice_transcript != NULL) {
            copy_text(state->voice_transcripts[i],
                      sizeof(state->voice_transcripts[i]),
                      source_task->voice_transcript);
            owned_task->voice_transcript = state->voice_transcripts[i];
        } else {
            owned_task->voice_transcript = NULL;
        }
        const slashvibe_working_history_t *history =
            source_task->prompt_history != NULL ?
                source_task->prompt_history : source_task->working_history;
        if(history != NULL) {
            state->working_histories[i] = *history;
            if(state->working_histories[i].count > SLASHVIBE_WORKING_MESSAGE_COUNT_MAX) {
                state->working_histories[i].count = SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
            }
            for(uint8_t j = 0; j < state->working_histories[i].count; ++j) {
                state->working_histories[i]
                    .messages[j][SLASHVIBE_WORKING_MESSAGE_TEXT_MAX] = '\0';
            }
        }
        owned_task->working_history = source_task->working_history != NULL ?
            &state->working_histories[i] : NULL;
        owned_task->prompt_history = source_task->prompt_history != NULL ?
            &state->working_histories[i] : NULL;
        if(source_task->working_items != NULL) {
            state->working_items[i] = *source_task->working_items;
            if(state->working_items[i].count > SLASHVIBE_WORKING_ITEM_COUNT_MAX) {
                state->working_items[i].count = SLASHVIBE_WORKING_ITEM_COUNT_MAX;
            }
            for(uint8_t j = 0; j < state->working_items[i].count; ++j) {
                state->working_items[i].items[j]
                    .text[SLASHVIBE_WORKING_ITEM_TEXT_MAX] = '\0';
            }
            owned_task->working_items = &state->working_items[i];
        } else {
            owned_task->working_items = NULL;
        }
    }
    for(uint8_t i = count; i < SLASHVIBE_APP_MAX_TASKS; ++i) {
        state->workspace.tasks[i].voice_transcript = NULL;
        state->workspace.tasks[i].working_history = NULL;
        state->workspace.tasks[i].prompt_history = NULL;
        state->workspace.tasks[i].working_items = NULL;
    }
    sv_dashboard_state_sort_tasks(state);
}

bool sv_dashboard_state_rebind_snapshot_sequence(sv_dashboard_state_t *state,
                                                 uint64_t snapshot_sequence)
{
    if(state == NULL || snapshot_sequence == 0U ||
       state->workspace.sequence == snapshot_sequence) {
        return false;
    }

    state->workspace.sequence = snapshot_sequence;
    uint8_t count = sv_app_workspace_count(&state->workspace);
    for(uint8_t i = 0; i < count; ++i) {
        state->workspace.tasks[i].sequence = snapshot_sequence;
    }
    return true;
}

uint8_t sv_dashboard_state_task_index(const sv_dashboard_state_t *state,
                                      uint64_t task_id)
{
    if(state == NULL || task_id == 0U) return SV_DASHBOARD_INDEX_NONE;
    uint8_t count = sv_app_workspace_count(&state->workspace);
    for(uint8_t i = 0; i < count; ++i) {
        if(state->workspace.tasks[i].task_id == task_id) return i;
    }
    return SV_DASHBOARD_INDEX_NONE;
}

uint8_t sv_dashboard_state_focus_index(const sv_dashboard_state_t *state)
{
    return state != NULL ?
        sv_dashboard_state_task_index(state, state->focus_task_id) :
        SV_DASHBOARD_INDEX_NONE;
}

uint8_t sv_dashboard_state_detail_index(const sv_dashboard_state_t *state)
{
    return state != NULL ?
        sv_dashboard_state_task_index(state, state->detail_task_id) :
        SV_DASHBOARD_INDEX_NONE;
}

const sv_host_task_t *sv_dashboard_state_focused_task(
    const sv_dashboard_state_t *state)
{
    uint8_t index = sv_dashboard_state_focus_index(state);
    return state != NULL && index != SV_DASHBOARD_INDEX_NONE ?
        &state->workspace.tasks[index] : NULL;
}

void sv_dashboard_state_read_state(const sv_dashboard_state_t *state, sv_task_read_state_t *out)
{
    memset(out, 0, sizeof(*out));
    out->count = state->attention_record_count;
    out->authority = state->workspace.task_catalog.authority;
    out->epoch = state->workspace.task_catalog.epoch;
    memcpy(out->records, state->attention_records, sizeof(out->records));
}

uint64_t sv_dashboard_state_neighbor_task(const sv_dashboard_state_t *state, int8_t direction)
{
    if(state == NULL || (direction != -1 && direction != 1)) return 0U;
    sv_task_read_state_t reading;
    sv_dashboard_state_read_state(state, &reading);
    uint64_t order[SLASHVIBE_TASK_CATALOG_CAPACITY];
    uint8_t count = sv_task_catalog_order(&state->workspace.task_catalog, &reading, order);
    for(uint8_t i = 0U; i < count; ++i) {
        if(order[i] != state->focus_task_id) continue;
        int next = i + direction;
        return next >= 0 && next < count ? order[next] : 0U;
    }
    return 0U;
}

bool sv_dashboard_state_set_host_platform(sv_dashboard_state_t *state,
                                          sv_app_host_platform_t platform)
{
    if(state == NULL || state->host_platform == platform) return false;
    state->host_platform = platform;
    return true;
}
