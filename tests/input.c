#include "checks.h"
#include "deadline.h"
#include "sv_smoke_input.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"
#include <string.h>

static const uint8_t source_id[16] = {'S','V','6','S','M','O','K','E'};
static const struct { uint8_t kind, element, phase; int32_t value; slashvibe_action_input_t action; } steps[] = {
    {SV_INPUT_KIND_JOYSTICK, SV_INPUT_ELEMENT_DIRECTION, SV_INPUT_PHASE_DIRECTION, SV_INPUT_JOYSTICK_RIGHT, SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT},
    {SV_INPUT_KIND_JOYSTICK, SV_INPUT_ELEMENT_DIRECTION, SV_INPUT_PHASE_DIRECTION, SV_INPUT_JOYSTICK_CENTER, SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP},
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY2, SV_INPUT_PHASE_DOWN, 1, SLASHVIBE_ACTION_INPUT_KEY2_DOWN},
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY2, SV_INPUT_PHASE_UP, 0, SLASHVIBE_ACTION_INPUT_KEY2_UP},
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY3, SV_INPUT_PHASE_DOWN, 1, SLASHVIBE_ACTION_INPUT_KEY3_DOWN},
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY3, SV_INPUT_PHASE_UP, 0, SLASHVIBE_ACTION_INPUT_KEY3_UP},
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY4, SV_INPUT_PHASE_DOWN, 1, SLASHVIBE_ACTION_INPUT_KEY4_DOWN},
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY4, SV_INPUT_PHASE_UP, 0, SLASHVIBE_ACTION_INPUT_KEY4_UP},
    /* End marker for the same FIFO; confirmed that all previous test edges have been properly distributed through normal UI input. */
    {SV_INPUT_KIND_BUTTON, SV_INPUT_ELEMENT_KEY1, SV_INPUT_PHASE_UP, 0, SLASHVIBE_ACTION_INPUT_KEY1_UP},
};
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t generation, active_epoch, seen;
static bool failed;

bool sv_smoke_input_observe(const sv_input_sample_t *sample)
{
    if(!sample->has_event || sample->event.source_boot_id != 1 ||
       memcmp(sample->event.source_device_id, source_id, sizeof(source_id))) return false;
    const sv_input_event_t *event = &sample->event;
    taskENTER_CRITICAL(&lock);
    if(active_epoch && event->connection_epoch == active_epoch) {
        unsigned i = event->source_sequence - 1;
        if(i >= sizeof(steps) / sizeof(steps[0])) failed = true;
        else {
            uint32_t bit = UINT32_C(1) << i;
            if((seen & bit) || seen != bit - 1 || sample->has_time ||
               sample->input != steps[i].action || event->kind != steps[i].kind ||
               event->element_id != steps[i].element || event->phase != steps[i].phase ||
               event->value != steps[i].value || event->presence_flags != SV_INPUT_HAS_SOURCE_BOOT_ID ||
               event->duration_ms != (steps[i].phase == SV_INPUT_PHASE_UP ? 40U : 0U)) failed = true;
            seen |= bit;
        }
    }
    taskEXIT_CRITICAL(&lock);
    return true;
}

esp_err_t sv_smoke_input_check(int64_t deadline_us, sv_smoke_result_t *out)
{
    *out = (sv_smoke_result_t){.expected_count = 8};
    slashvibe_action_input_port_snapshot_t before;
    slashvibe_action_input_port_snapshot(&before);
    if(!before.ui_ready) return ESP_ERR_INVALID_STATE;
    if(before.depth) return ESP_ERR_NOT_FINISHED;
    taskENTER_CRITICAL(&lock);
    if(active_epoch) { taskEXIT_CRITICAL(&lock); return ESP_ERR_NOT_FINISHED; }
    if(++generation == 0) ++generation;
    uint32_t epoch = active_epoch = generation;
    seen = 0;failed = false;
    taskEXIT_CRITICAL(&lock);
    esp_err_t result = ESP_OK;
    for(unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        if(!sv_smoke_remaining_ms(deadline_us)) { result = ESP_ERR_TIMEOUT; break; }
        sv_input_event_t event = {.source_boot_id = 1, .connection_epoch = epoch,
            .source_sequence = i + 1, .presence_flags = SV_INPUT_HAS_SOURCE_BOOT_ID,
            .kind = steps[i].kind, .element_id = steps[i].element, .phase = steps[i].phase,
            .value = steps[i].value, .duration_ms = steps[i].phase == SV_INPUT_PHASE_UP ? 40 : 0};
        memcpy(event.source_device_id, source_id, sizeof(source_id));
        /* Do not modify the deduplication records in the actual TX report; it is the responsibility of the normal UI task to handle this. */
        result = sv_input_submit_event(&event, false);
        if(result != ESP_OK) break;
        for(;;) {
            taskENTER_CRITICAL(&lock);
            bool observed = (seen & (UINT32_C(1) << i)) != 0;
            bool invalid = failed;
            taskEXIT_CRITICAL(&lock);
            if(invalid) { result = ESP_FAIL; break; }
            if(observed) break;
            if(sv_smoke_remaining_ms(deadline_us) < portTICK_PERIOD_MS) { result = ESP_ERR_TIMEOUT; break; }
            vTaskDelay(1);
        }
        if(result != ESP_OK) break;
        if(i < 8) { ++out->count;out->epoch = epoch;out->first_sequence = 1;out->last_sequence = i + 1; }
    }
    taskENTER_CRITICAL(&lock);
    if(failed && result == ESP_OK) result = ESP_FAIL;
    active_epoch = 0;
    taskEXIT_CRITICAL(&lock);
    return result;
}
