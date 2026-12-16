#include "slashvibe_hostlink_state.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "slashvibe_snapshot_store.h"
#include "sv_hostlink_tasks.h"

static sv_snapshot_store_t *s_snapshot_stores;
static sv_snapshot_store_t *s_active_store;
static sv_snapshot_store_t *s_staging_store;
static _Atomic(SemaphoreHandle_t) s_snapshot_mutex;
static bool s_state_ready;
static bool s_projection_ready;
static bool s_snapshot_staged;
static uint64_t s_publication_version; /* Protected by s_snapshot_mutex. */
#ifdef SLASHVIBE_HOST_TEST
static bool s_test_fail_next_stage;
#endif

/* UINT32_MAX represents the infinite waiting sentinel, and the snapshot entry only accepts a limited budget. */
static bool snapshot_lock(uint32_t timeout_ms)
{
    SemaphoreHandle_t mutex = atomic_load(&s_snapshot_mutex);
    return timeout_ms != UINT32_MAX && mutex != NULL &&
           xSemaphoreTake(mutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

static void snapshot_unlock(void)
{
    (void)xSemaphoreGive(s_snapshot_mutex);
}

_Static_assert(SV_HOST_TASK_WINDOW_MAX == SLASHVIBE_HOSTLINK_MAX_CARDS,
               "the reader must fit a complete published window");
_Static_assert(sizeof(((sv_host_task_summary_t *)0)->title) ==
               sizeof(((slashvibe_card_state_t *)0)->title), "task title width");

static sv_host_tasks_result_t lock_published(void)
{
    if(s_snapshot_mutex == NULL) return SV_HOST_TASKS_NO_SNAPSHOT;
    if(!snapshot_lock(0)) return SV_HOST_TASKS_BUSY;
    if(!s_state_ready || !s_projection_ready || !s_active_store->has_committed_snapshot) {
        snapshot_unlock();
        return SV_HOST_TASKS_NO_SNAPSHOT;
    }
    return SV_HOST_TASKS_OK;
}

sv_host_tasks_result_t sv_hostlink_tasks_read_window(sv_host_task_window_t *out)
{
    if(out == NULL) return SV_HOST_TASKS_INVALID_ARGUMENT;
    sv_host_tasks_result_t result = lock_published();
    if(result != SV_HOST_TASKS_OK) return result;
    const slashvibe_cards_state_t *cards = &s_active_store->cards;
    out->version = s_publication_version;
    out->sequence = cards->snapshot_sequence;
    out->count = cards->count;
    for(uint8_t i = 0U; i < cards->count; ++i) {
        const slashvibe_card_state_t *task = &cards->cards[i];
        out->tasks[i].task_id = task->task_id;
        out->tasks[i].state = (sv_host_task_state_t)task->board_state;
        memcpy(out->tasks[i].title, task->title, sizeof(task->title));
    }
    snapshot_unlock();
    return SV_HOST_TASKS_OK;
}

sv_host_tasks_result_t sv_hostlink_tasks_read_detail(
    uint64_t version, uint64_t task_id, sv_host_task_detail_t *out)
{
    if(out == NULL) return SV_HOST_TASKS_INVALID_ARGUMENT;
    sv_host_tasks_result_t result = lock_published();
    if(result != SV_HOST_TASKS_OK) return result;

    const slashvibe_cards_state_t *cards = &s_active_store->cards;
    if(s_publication_version != version) {
        snapshot_unlock();
        return SV_HOST_TASKS_CHANGED;
    }
    for(uint8_t i = 0; i < cards->count; ++i) {
        const slashvibe_card_state_t *task = &cards->cards[i];
        if(task->task_id != task_id) continue;
        memset(out, 0, sizeof(*out));
        out->sequence = cards->snapshot_sequence;
        out->version = version;
        out->task_id = task_id;
        memcpy(out->prompt, task->prompt_text, sizeof(out->prompt));
        memcpy(out->progress, task->progress_text, sizeof(out->progress));
        memcpy(out->reply, task->reply_text, sizeof(out->reply));
        const slashvibe_working_history_t *history = task->prompt_history ?
            task->prompt_history : task->working_history;
        if(history) out->history = *history;
        if(task->working_items) out->working_items = *task->working_items;
        out->waiting.has_waiting = task->waiting.has_waiting;
        out->waiting.can_open_host_session = task->waiting.can_open_host_session;
        out->waiting.draft = task->waiting.draft;
        out->waiting.question_type = task->waiting.question_type;
        out->waiting.right_action = task->waiting.right_action;
        out->waiting.can_go_back = task->waiting.can_go_back;
        out->waiting.can_skip = task->waiting.can_skip;
        out->waiting.completing_on_mac = task->waiting.completing_on_mac;
        out->waiting.question_index = task->waiting.question_index;
        out->waiting.question_total = task->waiting.question_total;
        out->waiting.waiting_id = task->waiting.waiting_id;
        out->waiting.selected_option_id = task->waiting.selected_option_id;
        out->waiting.option_count = task->waiting.option_count;
        memcpy(out->waiting.question, task->waiting.question, sizeof(out->waiting.question));
        for(uint8_t n = 0; n < task->waiting.option_count; ++n) {
            out->waiting.options[n].kind = (sv_host_waiting_option_kind_t)task->waiting.options[n].kind;
            out->waiting.options[n].option_id = task->waiting.options[n].option_id;
            memcpy(out->waiting.options[n].label, task->waiting.options[n].label,
                   sizeof(out->waiting.options[n].label));
        }
        snapshot_unlock();
        return SV_HOST_TASKS_OK;
    }
    snapshot_unlock();
    return SV_HOST_TASKS_NOT_FOUND;
}

static void clear_borrowed_content(slashvibe_card_state_t *card)
{
    if(card == NULL) return;
    card->voice_transcript = NULL;
    card->working_history = NULL;
    card->prompt_history = NULL;
    card->working_items = NULL;
}

bool slashvibe_hostlink_state_init(void)
{
    /* CDC Serial initialization. The lock is released to the UI only after the initial initialization is completed; when retrying, the existing lock is used first. */
    SemaphoreHandle_t mutex = atomic_load(&s_snapshot_mutex);
    if(mutex == NULL) mutex = xSemaphoreCreateMutex();
    if(mutex == NULL || xSemaphoreTake(mutex, 0) != pdTRUE) return false;
    if(s_snapshot_stores == NULL) {
        s_snapshot_stores = heap_caps_calloc(2U, sizeof(*s_snapshot_stores),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(s_snapshot_stores != NULL) {
            s_active_store = &s_snapshot_stores[0];
            s_staging_store = &s_snapshot_stores[1];
        }
    }
    if(s_active_store != NULL) sv_snapshot_store_reset(s_active_store);
    if(s_staging_store != NULL) sv_snapshot_store_reset(s_staging_store);
    s_state_ready = s_active_store != NULL && s_staging_store != NULL;
    s_projection_ready = false;
    s_snapshot_staged = false;
    bool ready = s_state_ready;
    atomic_store(&s_snapshot_mutex, mutex);
    xSemaphoreGive(mutex);
    return ready;
}

bool slashvibe_hostlink_state_ready_with_timeout(uint32_t timeout_ms,
                                                 bool *out_ready)
{
    if(out_ready == NULL || !snapshot_lock(timeout_ms)) {
        return false;
    }
    *out_ready = s_state_ready;
    snapshot_unlock();
    return true;
}

bool slashvibe_hostlink_state_stage_with_timeout(
    const slashvibe_card_state_t *card,
    const slashvibe_cards_state_t *cards,
    uint32_t timeout_ms)
{
#ifdef SLASHVIBE_HOST_TEST
    if(s_test_fail_next_stage) {
        s_test_fail_next_stage = false;
        return false;
    }
#endif
    if(!snapshot_lock(timeout_ms)) return false;
    bool committed = s_state_ready && s_staging_store != NULL &&
                     sv_snapshot_store_commit_projection(
                         s_staging_store, s_active_store, card, cards);
    s_snapshot_staged = committed;
    if(!committed) snapshot_unlock();
    return committed;
}

#ifdef SLASHVIBE_HOST_TEST
void slashvibe_hostlink_state_test_fail_next_stage(void)
{
    s_test_fail_next_stage = true;
}

bool slashvibe_hostlink_state_test_hold_mutex(void)
{
    return snapshot_lock(0);
}

void slashvibe_hostlink_state_test_release_mutex(void)
{
    snapshot_unlock();
}
#endif

void slashvibe_hostlink_state_confirm_staged(void)
{
    if(!s_snapshot_staged) return;
    sv_snapshot_store_t *previous_active = s_active_store;
    s_active_store = s_staging_store;
    s_staging_store = previous_active;
    s_snapshot_staged = false;
    ++s_publication_version;
    s_projection_ready = true;
    snapshot_unlock();
}

void slashvibe_hostlink_state_abort_staged(void)
{
    if(!s_snapshot_staged) return;
    if(s_staging_store != NULL) sv_snapshot_store_reset(s_staging_store);
    s_snapshot_staged = false;
    snapshot_unlock();
}

bool slashvibe_hostlink_state_mark_projection_unavailable_with_timeout(
    uint32_t timeout_ms)
{
    if(!snapshot_lock(timeout_ms)) {
        return false;
    }
    s_projection_ready = false;
    snapshot_unlock();
    return true;
}

bool slashvibe_hostlink_state_projection_ready_with_timeout(
    uint32_t timeout_ms,
    bool *out_ready)
{
    if(out_ready == NULL || !snapshot_lock(timeout_ms)) {
        return false;
    }
    *out_ready = s_state_ready && s_projection_ready;
    snapshot_unlock();
    return true;
}

bool slashvibe_hostlink_try_read_cards(slashvibe_hostlink_cards_reader_t reader,
                                       void *user_ctx)
{
    if(reader == NULL || !snapshot_lock(0)) return false;
    if(!s_state_ready) {
        snapshot_unlock();
        return false;
    }

    slashvibe_hostlink_status_t status = SLASHVIBE_HOSTLINK_DISCONNECTED;
    const slashvibe_cards_state_t *cards = NULL;
    if(s_projection_ready && s_active_store != NULL &&
       s_active_store->has_committed_snapshot) {
        status = sv_snapshot_store_copy_cards(s_active_store, NULL);
        cards = &s_active_store->cards;
    }
    reader(status, cards, user_ctx);
    snapshot_unlock();
    return true;
}

bool sv_hostlink_tasks_capture_summary(sv_hostlink_task_summary_t *summary,
                                       uint32_t timeout_ms,
                                       slashvibe_hostlink_status_t *out_status)
{
    if(summary == NULL || out_status == NULL || !snapshot_lock(timeout_ms)) {
        return false;
    }
    sv_hostlink_task_summary_t captured = {.selected_index = 0xFFU};
    slashvibe_hostlink_status_t status = SLASHVIBE_HOSTLINK_DISCONNECTED;
    if(s_state_ready && s_projection_ready && s_active_store != NULL) {
        status = sv_snapshot_store_copy_cards(s_active_store, NULL);
        if(status != SLASHVIBE_HOSTLINK_DISCONNECTED) {
            const slashvibe_cards_state_t *cards = &s_active_store->cards;
            captured.has_cards = cards->has_cards;
            captured.count = cards->count;
            captured.selected_index = cards->selected_index;
            captured.snapshot_sequence = cards->snapshot_sequence;
            if(cards->selected_index < cards->count &&
               cards->selected_index < SLASHVIBE_HOSTLINK_MAX_CARDS) {
                const char *reply = cards->cards[cards->selected_index].reply_text;
                while(captured.selected_reply_bytes < sizeof(cards->cards[0].reply_text) &&
                      reply[captured.selected_reply_bytes] != '\0') {
                    captured.selected_reply_bytes++;
                }
            }
        }
    }
    *summary = captured;
    *out_status = status;
    snapshot_unlock();
    return true;
}

bool slashvibe_hostlink_get_cards_status_with_timeout(
    slashvibe_cards_state_t *out,
    uint32_t timeout_ms,
    slashvibe_hostlink_status_t *out_status)
{
    if(out_status == NULL || !snapshot_lock(timeout_ms)) {
        return false;
    }
    slashvibe_hostlink_status_t status = s_state_ready && s_projection_ready &&
                                         s_active_store != NULL ?
        sv_snapshot_store_copy_cards(s_active_store, out) :
        SLASHVIBE_HOSTLINK_DISCONNECTED;
    if(status == SLASHVIBE_HOSTLINK_DISCONNECTED && out != NULL) {
        memset(out, 0, sizeof(*out));
        out->selected_index = 0xFFU;
    }
    if(out != NULL) {
        uint8_t count = out->count < SLASHVIBE_HOSTLINK_MAX_CARDS ?
                        out->count : SLASHVIBE_HOSTLINK_MAX_CARDS;
        for(uint8_t i = 0U; i < count; ++i) clear_borrowed_content(&out->cards[i]);
    }
    *out_status = status;
    snapshot_unlock();
    return true;
}
