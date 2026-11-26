#include "sv_input.h"
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/queue.h"

enum {
    ACTION_INPUT_QUEUE_CAPACITY = 16,
    /* Direction bursts leave room for semantic/control edges. */
    ACTION_INPUT_EDGE_RESERVE = 4,
};

typedef struct {
    sv_input_sample_t sample;
    uint32_t navigation_generation;
} queued_action_input_t;

static StaticQueue_t s_queue_storage;
static uint8_t s_queue_buffer[ACTION_INPUT_QUEUE_CAPACITY *
                              sizeof(queued_action_input_t)];
static QueueHandle_t s_queue;
/* Admission, zero-wait queue operations and barriers share one short lock.
 * Nothing can remain reserved across a STOP or UI pause. */
static portMUX_TYPE s_input_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_ui_ready;
static bool s_host_asleep;
static uint32_t s_host_display_changed_ms;
static uint32_t s_rejected_host_asleep;
static uint32_t s_host_display_barriers;
static bool s_stop_pending;
static sv_input_sample_t s_stop_sample;
/* One receipt per physical control. UP replaces DOWN so sequence rollover
 * after a completed press cannot suppress the next press. */
static sv_input_event_t s_last_reliable[5];
static uint32_t s_navigation_generation;
static uint32_t s_processed_count;
static uint32_t s_submitted;
static uint32_t s_consumed;
static uint32_t s_rejected_not_ready;
static uint32_t s_rejected_full;
static uint32_t s_discarded_stale;
static uint32_t s_reset_count;
static slashvibe_action_input_t s_last_submitted;
static slashvibe_action_input_t s_last_consumed;

static bool action_input_is_priority_edge(slashvibe_action_input_t input)
{
    switch(input) {
    case SLASHVIBE_ACTION_INPUT_ACTIVATE:
    case SLASHVIBE_ACTION_INPUT_KEY1_DOWN:
    case SLASHVIBE_ACTION_INPUT_KEY1_UP:
    case SLASHVIBE_ACTION_INPUT_KEY2_DOWN:
    case SLASHVIBE_ACTION_INPUT_KEY2_UP:
    case SLASHVIBE_ACTION_INPUT_KEY3_UP:
    case SLASHVIBE_ACTION_INPUT_KEY4_DOWN:
    case SLASHVIBE_ACTION_INPUT_KEY4_UP:
    case SLASHVIBE_ACTION_INPUT_KEY3_DOWN:
        return true;
    default:
        return false;
    }
}

esp_err_t slashvibe_action_input_port_start(void)
{
    taskENTER_CRITICAL(&s_input_mux);
    if(s_queue == NULL) {
        s_queue = xQueueCreateStatic(ACTION_INPUT_QUEUE_CAPACITY,
                                     sizeof(queued_action_input_t),
                                     s_queue_buffer,
                                     &s_queue_storage);
    }
    const esp_err_t result = s_queue != NULL ? ESP_OK : ESP_ERR_NO_MEM;
    taskEXIT_CRITICAL(&s_input_mux);
    return result;
}

void slashvibe_action_input_port_set_ui_ready(bool ready)
{
    taskENTER_CRITICAL(&s_input_mux);
    if(!ready) {
        if(s_ui_ready) ++s_reset_count;
        if(s_queue != NULL) (void)xQueueReset(s_queue);
        /* A physical CENTER must survive the pause to reconcile held input. */
    }
    s_ui_ready = ready;
    taskEXIT_CRITICAL(&s_input_mux);
}

void slashvibe_action_input_port_set_host_display_barrier(bool asleep, uint32_t changed_ms)
{
    taskENTER_CRITICAL(&s_input_mux);
    if(s_host_asleep != asleep || s_host_display_changed_ms != changed_ms) {
        if(s_queue != NULL) (void)xQueueReset(s_queue);
        ++s_navigation_generation;
        ++s_host_display_barriers;
        s_stop_pending = false;
        memset(s_last_reliable, 0, sizeof(s_last_reliable));
    }
    s_host_asleep = asleep;
    s_host_display_changed_ms = changed_ms;
    taskEXIT_CRITICAL(&s_input_mux);
}

void slashvibe_action_input_port_set_host_display_asleep(bool asleep)
{
    slashvibe_action_input_port_set_host_display_barrier(asleep, 0U);
}

static bool same_event(const sv_input_event_t *a, const sv_input_event_t *b)
{
    return a->connection_epoch == b->connection_epoch && a->source_boot_id == b->source_boot_id &&
           a->source_sequence == b->source_sequence && a->kind == b->kind &&
           a->element_id == b->element_id && a->phase == b->phase &&
           memcmp(a->source_device_id, b->source_device_id, sizeof(a->source_device_id)) == 0;
}

void sv_input_reset_reliable(void)
{
    taskENTER_CRITICAL(&s_input_mux);
    memset(s_last_reliable, 0, sizeof(s_last_reliable));
    taskEXIT_CRITICAL(&s_input_mux);
}

void sv_input_source_lost(uint32_t epoch, uint32_t time_ms)
{
    taskENTER_CRITICAL(&s_input_mux);
    unsigned count = s_queue ? uxQueueMessagesWaiting(s_queue) : 0;
    for(unsigned i = 0; i < count; ++i) {
        queued_action_input_t item;
        if(xQueueReceive(s_queue, &item, 0) != pdPASS) break;
        if(item.sample.has_event && item.sample.event.connection_epoch == epoch) ++s_discarded_stale;
        else (void)xQueueSend(s_queue, &item, 0);
    }
    memset(s_last_reliable, 0, sizeof(s_last_reliable));
    s_stop_pending = true;
    s_stop_sample = (sv_input_sample_t){.input = SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP,
                                         .has_time = true, .sample_ms = time_ms};
    taskEXIT_CRITICAL(&s_input_mux);
}

static esp_err_t submit(const sv_input_sample_t *sample, bool reliable)
{
    const slashvibe_action_input_t input = sample->input;
    if(!sample->has_event && (input < SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT ||
       input > SLASHVIBE_ACTION_INPUT_KEY4_UP)) return ESP_ERR_INVALID_ARG;
    const bool timed = sample->has_time;
    esp_err_t result = ESP_OK;
    taskENTER_CRITICAL(&s_input_mux);
    if(s_host_asleep) {
        ++s_rejected_host_asleep;
        result = ESP_ERR_INVALID_STATE;
        goto done;
    }
    if(timed && s_host_display_changed_ms != 0U &&
       (int32_t)(sample->sample_ms - s_host_display_changed_ms) <= 0) {
        ++s_discarded_stale;
        result = ESP_ERR_INVALID_STATE;
        goto done;
    }
    if(!s_queue) { result = ESP_ERR_INVALID_STATE; goto done; }
    if(!s_ui_ready && input != SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP) {
        ++s_rejected_not_ready;
        result = ESP_ERR_INVALID_STATE;
        goto done;
    }
    if(reliable && same_event(&s_last_reliable[sample->event.element_id - 1], &sample->event))
        goto done;
    if(input == SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP) {
        ++s_navigation_generation;
        s_stop_pending = true;
        s_stop_sample = *sample;
    } else {
        const UBaseType_t limit = action_input_is_priority_edge(input) ?
            ACTION_INPUT_QUEUE_CAPACITY : ACTION_INPUT_QUEUE_CAPACITY - ACTION_INPUT_EDGE_RESERVE;
        const queued_action_input_t queued = {.sample = *sample, .navigation_generation = s_navigation_generation};
        if(uxQueueMessagesWaiting(s_queue) >= limit || xQueueSend(s_queue, &queued, 0) != pdPASS) {
            ++s_rejected_full;
            result = ESP_ERR_TIMEOUT;
            goto done;
        }
    }
    if(reliable) s_last_reliable[sample->event.element_id - 1] = sample->event;
    s_last_submitted = input;
    ++s_submitted;
done:
    taskEXIT_CRITICAL(&s_input_mux);
    return result;
}

esp_err_t sv_input_submit_event(const sv_input_event_t *event, bool reliable)
{
    if(!sv_input_event_is_valid(event)) return ESP_ERR_INVALID_ARG;
    sv_input_sample_t sample = {.has_event = true, .event = *event,
        .has_time = (event->presence_flags & SV_INPUT_HAS_EVENT_TIME) != 0,
        .sample_ms = (event->presence_flags & SV_INPUT_HAS_EVENT_TIME) ? event->event_time_ms : UINT32_MAX};
    (void)sv_input_event_action(event, &sample.input);
    return submit(&sample, reliable);
}

esp_err_t slashvibe_action_input_port_submit(slashvibe_action_input_t input)
{
    const sv_input_sample_t sample = {.input = input, .sample_ms = UINT32_MAX};
    return submit(&sample, false);
}

esp_err_t slashvibe_action_input_port_submit_at(slashvibe_action_input_t input, uint32_t sample_ms)
{
    const sv_input_sample_t sample = {.input = input, .sample_ms = sample_ms, .has_time = true};
    return submit(&sample, false);
}

bool sv_input_take_sample(sv_input_sample_t *sample)
{
    if(!sample) return false;
    bool found = false;
    taskENTER_CRITICAL(&s_input_mux);
    if(!s_queue || !s_ui_ready || s_host_asleep) goto done;
    if(s_stop_pending) {
        s_stop_pending = false;
        *sample = s_stop_sample;
        found = true;
    } else {
        queued_action_input_t queued;
        for(unsigned scanned = 0; scanned < ACTION_INPUT_QUEUE_CAPACITY; ++scanned) {
            if(xQueueReceive(s_queue, &queued, 0) != pdPASS) break;
            const bool direction = queued.sample.input >= SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT &&
                                   queued.sample.input <= SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN;
            if(direction && queued.navigation_generation != s_navigation_generation) {
                ++s_discarded_stale;
                continue;
            }
            *sample = queued.sample;
            found = true;
            break;
        }
    }
    if(found) {
        s_last_consumed = sample->input;
        ++s_consumed;
    }
done:
    taskEXIT_CRITICAL(&s_input_mux);
    return found;
}

void slashvibe_action_input_port_acknowledge_processed(void)
{
    taskENTER_CRITICAL(&s_input_mux);
    ++s_processed_count;
    taskEXIT_CRITICAL(&s_input_mux);
}

uint32_t slashvibe_action_input_port_processed_count(void)
{
    taskENTER_CRITICAL(&s_input_mux);
    const uint32_t count = s_processed_count;
    taskEXIT_CRITICAL(&s_input_mux);
    return count;
}

void slashvibe_action_input_port_snapshot(
    slashvibe_action_input_port_snapshot_t *snapshot)
{
    if(snapshot == NULL) return;
    taskENTER_CRITICAL(&s_input_mux);
    *snapshot = (slashvibe_action_input_port_snapshot_t) {
        .submitted = s_submitted,
        .consumed = s_consumed,
        .rejected_not_ready = s_rejected_not_ready,
        .rejected_full = s_rejected_full,
        .discarded_stale = s_discarded_stale,
        .reset_count = s_reset_count,
        .rejected_host_asleep = s_rejected_host_asleep,
        .host_display_barriers = s_host_display_barriers,
        .depth = s_queue != NULL ? uxQueueMessagesWaiting(s_queue) : 0U,
        .last_submitted = s_last_submitted,
        .last_consumed = s_last_consumed,
        .ui_ready = s_ui_ready,
    };
    taskEXIT_CRITICAL(&s_input_mux);
}

bool slashvibe_action_input_port_take_sample(slashvibe_action_input_t *input, uint32_t *sample_ms)
{
    if(sample_ms) *sample_ms = UINT32_MAX;
    if(!input) return false;
    sv_input_sample_t sample;
    if(!sv_input_take_sample(&sample)) return false;
    *input = sample.input;
    if(sample_ms) *sample_ms = sample.sample_ms;
    return true;
}

bool slashvibe_action_input_port_take(slashvibe_action_input_t *input)
{
    return slashvibe_action_input_port_take_sample(input, NULL);
}
