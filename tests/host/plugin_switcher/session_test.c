/* Exercise the production worker one pass at a time using an in-memory CDC writer. */
#include "slashvibe_hostlink.c"

#include <stdio.h>

static uint32_t s_generation = 1U;
static bool s_streaming;
static bool s_block_next_lock;
static bool s_key_on_lock;
static bool s_fail_event;
static bool s_dismiss_on_write;
static uint8_t s_frames[32][61];
static unsigned s_writes;

static bool observe(uint8_t keys)
{
    const sv_input_physical_state_t sample = {
        .kind = SV_INPUT_CHANGE, .keys = keys, .pressed = keys,
    };
    return slashvibe_hostlink_observe_input(&sample);
}

bool xSemaphoreTake(SemaphoreHandle_t lock, uint32_t timeout_ms)
{
    assert(lock != NULL && timeout_ms > 0U);
    if(s_block_next_lock || *lock != 0U) {
        s_block_next_lock = false;
        return false;
    }
    ++*lock;
    if(s_key_on_lock) {
        s_key_on_lock = false;
        (void)observe(4U);
    }
    return true;
}

uint32_t usb_cdc_runtime_connection_generation(void)
{
    return s_generation;
}

uint32_t usb_cdc_runtime_request_generation(void)
{
    return s_generation;
}

void usb_cdc_runtime_notify_hostlink_timeout(void)
{
    assert(false);
}

bool slashvibe_hostlink_settings_config_reset_session(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return true;
}

bool sv_settings_service_is_ready_with_timeout(uint32_t timeout_ms, bool *out_ready)
{
    (void)timeout_ms;
    *out_ready = true;
    return true;
}

static bool streaming_active(void)
{
    return s_streaming;
}

const usb_ctl1_platform_t *usb_ctl1_platform(void)
{
    static const usb_ctl1_platform_t platform = {.streaming_active = streaming_active};
    return &platform;
}

esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
                                   uint32_t generation, uint32_t timeout_ms,
                                   uint32_t (*current_generation)(void))
{
    assert(address == SV_USB_DEVICE && body != NULL && size && timeout_ms > 0U);
    assert(!s_session_mux && *s_snapshot_transaction_mutex);
    if(generation != current_generation()) {
        return ESP_ERR_INVALID_STATE;
    }
    assert(s_writes < 32U && size <= sizeof(s_frames[0]));
    uint8_t *frame = s_frames[s_writes++];
    memcpy(frame, body, size);
    if(frame[0] == 0x2E) {
        assert(size == SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE);
        if(s_dismiss_on_write) {
            s_dismiss_on_write = false;
            slashvibe_hostlink_plugin_switcher_dismiss();
        }
        if(s_fail_event) {
            s_fail_event = false;
            return ESP_ERR_TIMEOUT;
        }
    }
    return ESP_OK;
}

static void flush(void)
{
    send_physical_reports();
    send_pending_plugin_events();
    assert(!*s_snapshot_transaction_mutex && !s_session_mux);
}

static uint32_t bind_catalog(uint8_t session, char name)
{
    const uint8_t hello[9] = {0x01, session};
    const uint8_t catalog[] = {
        0x2C, 1, 1, 0, 0, 0, 7, 0, 0, 0, 0, 0, 1, 0, 7, 0, 0, 0, 0, 1, (uint8_t)name,
    };
    slashvibe_hostlink_plugin_catalog_t out;
    slashvibe_hostlink_device_frame(hello, sizeof(hello));
    assert(!slashvibe_hostlink_plugin_catalog_read(&out));
    slashvibe_hostlink_device_frame(catalog, sizeof(catalog));
    assert(slashvibe_hostlink_plugin_catalog_read(&out));
    assert(out.session_generation && out.revision == 1U && out.plugins[0].name[0] == name);
    assert(s_plugin_event_count == 1U);
    flush();
    assert(s_frames[s_writes - 1U][0] == 0x2E && s_frames[s_writes - 1U][2] == 0U);
    s_writes = 0U;
    return out.session_generation;
}

static void queue_event(sv_plugin_switcher_event_t event, uint32_t id)
{
    assert(slashvibe_hostlink_plugin_switcher_event(event, 1U, id, s_session_generation));
}

static void recording_buttons(void)
{
    const uint8_t start[] = {0x2A, 1, 1, 1, 0, 0, 0};
    const uint8_t stop[] = {0x2A, 1, 2, 1, 0, 0, 0};
    const uint8_t restart[] = {0x2A, 1, 1, 2, 0, 0, 0};
    slashvibe_hostlink_device_frame(start, sizeof(start));
    assert(observe(0U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    flush();
    assert(!observe(2U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_SELECTED, 7U);
    assert(observe(0U));
    slashvibe_hostlink_device_frame(stop, sizeof(stop));
    assert(!observe(0U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    flush();
    slashvibe_hostlink_device_frame(restart, sizeof(restart));
    assert(!observe(4U));
    s_streaming = true;
    assert(observe(0U));
    s_streaming = false;
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CLOSED, 7U);
    assert(observe(0U));
    flush();
}

static void suspend_and_rebind(uint32_t first)
{
    slashvibe_hostlink_plugin_catalog_t out;
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    flush();
    s_writes = 0U;
    slashvibe_hostlink_cdc_set_suspended(true);
    assert(slashvibe_hostlink_plugin_catalog_read(&out) && out.session_generation == first);
    s_block_next_lock = true;
    assert(!slashvibe_hostlink_plugin_catalog_read(&out));
    assert(slashvibe_hostlink_plugin_session_current(first));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CLOSED, 7U);
    flush();
    assert(s_writes == 0U);
    slashvibe_hostlink_cdc_set_suspended(false);
    flush();
    assert(s_writes == 1U && s_frames[0][2] == SV_PLUGIN_SWITCHER_EVENT_CLOSED);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    const uint32_t second = bind_catalog(2U, 'B');
    assert(second != first && !s_plugin_switcher_open);
    assert(!slashvibe_hostlink_plugin_session_current(first));
    assert(!slashvibe_hostlink_plugin_switcher_event(
        SV_PLUGIN_SWITCHER_EVENT_OPENED, 1U, 7U, first));
}

static void report_order_and_retry(void)
{
    slashvibe_hostlink_navigation_present(SV_HOST_NAVIGATION_DETAIL_PAGE, 0, 1, 0, 7U, 1U);
    s_interactions.open = (sv_interaction_status_t){.task = 7U, .taken = true};
    assert(observe(0U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    flush();
    s_writes = 0U;
    assert(!observe(2U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_SELECTED, 7U);
    s_block_next_lock = true;
    flush();
    assert(!s_writes);
    s_fail_event = true;
    flush();
    assert(s_writes == 2U && s_frames[0][0] == 0x19 && s_frames[0][3] == 2U);
    assert(s_frames[1][0] == 0x2E && s_frames[1][2] == SV_PLUGIN_SWITCHER_EVENT_SELECTED);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    flush();
    assert(s_writes == 4U);
    assert(!memcmp(s_frames[1], s_frames[2], SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE));
    assert(s_frames[3][2] == SV_PLUGIN_SWITCHER_EVENT_OPENED);

    /* A report can also arrive while the worker waits for the transaction lock. */
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CLOSED, 7U);
    s_key_on_lock = true;
    flush();
    assert(s_writes == 4U);
    flush();
    assert(s_writes == 6U && s_frames[4][0] == 0x19 && s_frames[5][0] == 0x2E);

    /* A key pressed after an OPENED timeout must remain inside the host's input gate. */
    s_writes = 0U;
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    s_fail_event = true;
    flush();
    assert(!observe(2U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_SELECTED, 7U);
    flush();
    flush();
    assert(s_writes == 4U && s_frames[1][2] == SV_PLUGIN_SWITCHER_EVENT_OPENED);
    assert(s_frames[2][0] == 0x19 && s_frames[3][2] == SV_PLUGIN_SWITCHER_EVENT_SELECTED);

    /* All four actions can accumulate during a suspend before the first write. */
    s_writes = 0U;
    slashvibe_hostlink_cdc_set_suspended(true);
    (void)observe(8U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    assert(!observe(4U));
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CLOSED, 7U);
    slashvibe_hostlink_cdc_set_suspended(false);
    flush();
    flush();
    assert(s_writes == 4U);
    assert(s_frames[0][0] == 0x19 && s_frames[0][3] == 8U);
    assert(s_frames[1][0] == 0x2E && s_frames[1][2] == SV_PLUGIN_SWITCHER_EVENT_OPENED);
    assert(s_frames[2][0] == 0x19 && s_frames[2][3] == 4U);
    assert(s_frames[3][0] == 0x2E && s_frames[3][2] == SV_PLUGIN_SWITCHER_EVENT_CLOSED);
}

static void overflow_and_dismissal(void)
{
    s_writes = 0U;
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 0U);
    s_dismiss_on_write = true;
    s_fail_event = true;
    flush();
    flush();
    assert(s_writes == 1U && !s_plugin_event_count && !s_plugin_switcher_open);

    s_writes = 0U;
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    for(unsigned i = 0; i < HOSTLINK_PLUGIN_EVENT_CAPACITY; ++i) {
        queue_event(SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED, 0U);
    }
    queue_event(SV_PLUGIN_SWITCHER_EVENT_SELECTED, 7U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED, 0U);
    flush();
    assert(s_writes == HOSTLINK_PLUGIN_EVENT_CAPACITY && !s_plugin_event_count);
    assert(s_frames[0][2] == SV_PLUGIN_SWITCHER_EVENT_OPENED);
    assert(s_frames[s_writes - 2U][2] == SV_PLUGIN_SWITCHER_EVENT_SELECTED);
    assert(s_frames[s_writes - 1U][2] == SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED);

    /* Repeated catalog confirmations must not displace the only pending OPENED. */
    s_writes = 0U;
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED, 0U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 7U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED, 0U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CATALOG_ACCEPTED, 0U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_CLOSED, 7U);
    flush();
    assert(s_frames[1][2] == SV_PLUGIN_SWITCHER_EVENT_OPENED);
    assert(s_frames[3][2] == SV_PLUGIN_SWITCHER_EVENT_CLOSED);

    /* Overflow replaces old input with a baseline. The gate must still make progress. */
    s_writes = 0U;
    (void)observe(8U);
    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 0U);
    for(unsigned i = 0U; i < SV_INPUT_REPORT_CAPACITY; ++i) {
        (void)observe(i % 2U ? 2U : 0U);
    }
    flush();
    flush();
    assert(s_writes == 2U && s_frames[0][0] == 0x2E && s_frames[1][0] == 0x19);
    assert(s_frames[1][1] == SV_INPUT_BASELINE && !s_reports.count);

    queue_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 0U);
    ++s_generation;
    flush();
    assert(!s_plugin_event_count);
    slashvibe_hostlink_cdc_disconnected();
    assert(!slashvibe_hostlink_plugin_switcher_event(SV_PLUGIN_SWITCHER_EVENT_OPENED, 1U, 0U,
                                                     s_session_generation));
}

int main(void)
{
    slashvibe_hostlink_init((sv_hostlink_app_config_t){0});
    const uint32_t first = bind_catalog(1U, 'A');
    recording_buttons();
    suspend_and_rebind(first);
    report_order_and_retry();
    overflow_and_dismissal();
    puts("Plugin session checks passed");
    return 0;
}
