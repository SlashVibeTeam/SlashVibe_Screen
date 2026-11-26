#include "slashvibe_hostlink_navigation.h"

void sv_host_navigation_init(sv_host_navigation_state_t *state)
{
    if(state) *state = (sv_host_navigation_state_t) {
        .current = {.generation = 1, .focus = UINT8_MAX}, .dirty = true,
    };
}

bool sv_host_navigation_present(sv_host_navigation_state_t *state,
                                uint8_t page, uint8_t focus, uint8_t count,
                                int32_t scroll_y, uint64_t task_id,
                                uint64_t snapshot_sequence, uint32_t now_ms)
{
    if(!state || state->exhausted || page > 4U) return false;
    if(page != SV_HOST_NAVIGATION_DETAIL_PAGE) task_id = snapshot_sequence = 0;
    if(page == SV_HOST_NAVIGATION_DETAIL_PAGE && (!task_id || !snapshot_sequence)) return false;
    bool changed = state->current.page != page || state->current.task_id != task_id;
    if(changed) {
        if(state->current.generation == UINT64_MAX) { state->exhausted = true; return false; }
        ++state->current.generation;
        state->current.changed_at_ms = now_ms;
        state->dirty = true;
    }
    state->current.page = page;
    state->current.task_id = task_id;
    state->current.snapshot_sequence = snapshot_sequence;
    state->current.focus = focus;
    state->current.count = count;
    state->current.scroll_y = scroll_y;
    return true;
}

void sv_host_navigation_sent(sv_host_navigation_state_t *state, uint64_t generation)
{
    if(state && state->current.generation == generation) state->dirty = false;
}

const char *sv_host_navigation_page_name(uint8_t page)
{
    static const char *const names[] = {"LIST", "DETAIL", "TOKEN", "SETTINGS", "DIAGNOSTICS"};
    return page < sizeof(names) / sizeof(names[0]) ? names[page] : "-";
}
