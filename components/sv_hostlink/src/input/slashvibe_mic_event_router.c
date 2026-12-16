#include "slashvibe_mic_event_router.h"

#include <stdatomic.h>

#include "sdkconfig.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sv_input.h"
#include "hostlink/input_report.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_mic_control_runtime.h"

static const char *TAG = "mic_event_router";
static atomic_bool s_started;
static portMUX_TYPE s_local_route_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_suppressed_input_count;
static uint32_t s_host_display_barrier_ms;
static uint32_t s_host_display_session_generation;

static bool host_display_allows_business_input(const sv_input_event_t *event)
{
    slashvibe_host_display_state_snapshot_t host;
    const bool known = slashvibe_hostlink_get_host_display_state(&host);
    const uint32_t barrier_ms = known ? host.changed_ms : 0U;
    const uint32_t generation = known ? host.session_generation : 0U;
    taskENTER_CRITICAL(&s_local_route_mux);
    if(s_host_display_barrier_ms != barrier_ms || s_host_display_session_generation != generation) {
        sv_input_reset_reliable();
        s_host_display_barrier_ms = barrier_ms;
        s_host_display_session_generation = generation;
    }
    taskEXIT_CRITICAL(&s_local_route_mux);
    if(!known) return true;
    if(host.state == SLASHVIBE_HOST_DISPLAY_ASLEEP) return false;
    return event == NULL || (event->presence_flags & SV_INPUT_HAS_EVENT_TIME) == 0U ||
        host.changed_ms == 0U || (int32_t)(event->event_time_ms - host.changed_ms) > 0;
}

static bool business_input_gate(const sv_input_event_t *event, void *context)
{
    (void)context;
    if(host_display_allows_business_input(event)) return true;
    taskENTER_CRITICAL(&s_local_route_mux);
    const uint32_t count = ++s_suppressed_input_count;
    taskEXIT_CRITICAL(&s_local_route_mux);
    if(count == 1U || (count & 63U) == 0U) {
        ESP_LOGI(TAG, "Host display input barrier discarded=%lu source_seq=%lu",
                 (unsigned long)count, event != NULL ? (unsigned long)event->source_sequence : 0UL);
    }
    return false;
}

uint32_t slashvibe_mic_event_router_suppressed_input_count(void)
{
    taskENTER_CRITICAL(&s_local_route_mux);
    const uint32_t count = s_suppressed_input_count;
    taskEXIT_CRITICAL(&s_local_route_mux);
    return count;
}

#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
static esp_err_t observe(const sv_input_physical_state_t *sample, const sv_input_event_t *edges,
                         unsigned count)
{
    const bool host_owns_buttons = slashvibe_hostlink_observe_input(sample);
    if(sample->kind == SV_INPUT_SOURCE_LOST) {
        sv_input_source_lost(sample->epoch, sample->time_ms);
        return ESP_OK;
    }
    esp_err_t result = ESP_OK;
    for(unsigned i = 0; i < count; ++i) {
        if(!business_input_gate(&edges[i], NULL)) continue;
        if (host_owns_buttons && edges[i].kind == SV_INPUT_KIND_BUTTON &&
            edges[i].phase == SV_INPUT_PHASE_DOWN &&
            (edges[i].element_id == SV_INPUT_ELEMENT_KEY2 ||
             edges[i].element_id == SV_INPUT_ELEMENT_KEY3)) {
            continue;
        }
        esp_err_t err = sv_input_submit_event(&edges[i], edges[i].kind == SV_INPUT_KIND_BUTTON);
        if(err != ESP_OK) result = err;
    }
    return result;
}
#endif

bool slashvibe_mic_event_router_is_started(void)
{
    return atomic_load_explicit(&s_started, memory_order_acquire);
}

esp_err_t slashvibe_mic_event_router_start(void)
{
#if !CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    return ESP_ERR_NOT_SUPPORTED;
#else
    bool expected = false;
    if(!atomic_compare_exchange_strong(&s_started, &expected, true)) return ESP_OK;
    slashvibe_mic_control_set_input_sink(observe);
    slashvibe_mic_control_set_input_gate(business_input_gate, NULL);
    return ESP_OK;
#endif
}
