#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/task.h"
#include "slashvibe_action_input_port.h"
#include "slashvibe_debug_command_ui.h"
#include "slashvibe_dashboard_command_debug.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_input_command_runtime.h"

static pthread_t caller, worker;
static _Thread_local bool on_ui;
static sv_host_task_t tasks[SLASHVIBE_APP_MAX_TASKS];
static uint8_t task_count, focus;
static char received[SLASHVIBE_APP_MAX_TASKS + 4][320];
static size_t received_count;
static uint32_t batch_generation = 7, live_generation = 7, ticks;
static unsigned stale_writes;
static bool change_after_header, reconnect_after_header, motion_ready;
static bool skip_worker, stall_worker;
static atomic_bool in_capture, release_capture;

static void send_line(const char *line, void *unused)
{
    (void)unused;
    assert(!on_ui && pthread_equal(caller, pthread_self()));
    assert(received_count < sizeof(received) / sizeof(received[0]));
    assert(strlen(line) < sizeof(received[0]));
    strcpy(received[received_count++], line);
}

static uint32_t request_generation(void) { return batch_generation; }

static void *replace_projection(void *unused)
{
    (void)unused;
    memset(tasks, 0, sizeof(tasks));
    task_count = 0;
    focus = 0;
    return NULL;
}

static esp_err_t bound_line(const char *line, uint32_t generation, uint32_t timeout_ms)
{
    assert(!on_ui && generation == batch_generation && timeout_ms == 100);
    if(generation != live_generation) {
        ++stale_writes;
        return ESP_ERR_INVALID_STATE;
    }
    send_line(line, NULL);
    if(received_count == 1 && change_after_header) {
        /* During the first-line output of CDC, the UI has switched to projection mode. Subsequent lines still remain in the captured state from before. */
        pthread_t update;
        assert(pthread_create(&update, NULL, replace_projection, NULL) == 0);
        assert(pthread_join(update, NULL) == 0);
    }
    if(received_count == 1 && reconnect_after_header) ++live_generation;
    return ESP_OK;
}

bool slashvibe_hostlink_get_host_display_state(slashvibe_host_display_state_snapshot_t *out)
{
    *out = (slashvibe_host_display_state_snapshot_t){.state = SLASHVIBE_HOST_DISPLAY_ASLEEP};
    return true;
}

static void *process_on_ui(void *unused)
{
    (void)unused;
    on_ui = true;
    assert(slashvibe_input_command_runtime_process_pending());
    return NULL;
}

TickType_t xTaskGetTickCount(void) { return ticks; }

void vTaskDelay(TickType_t delay)
{
    assert(!on_ui && slashvibe_input_command_runtime_has_pending());
    ticks += delay;
    if(skip_worker) {
        ticks += 2000;
        return;
    }
    assert(pthread_create(&worker, NULL, process_on_ui, NULL) == 0);
    if(stall_worker) {
        while(!atomic_load(&in_capture)) sched_yield();
        ticks += 2000;
    } else {
        assert(pthread_join(worker, NULL) == 0);
    }
}

static uint8_t get_count(void *unused)
{
    (void)unused;
    assert(on_ui);
    if(stall_worker) {
        atomic_store(&in_capture, true);
        while(!atomic_load(&release_capture)) sched_yield();
    }
    return task_count;
}
static uint8_t get_focus(void *unused) { (void)unused; assert(on_ui); return focus; }
static int32_t get_scroll(void *unused) { (void)unused; assert(on_ui); return 19; }
static large_dashboard_page_t get_page(void *unused) { (void)unused; assert(on_ui); return LARGE_DASHBOARD_PAGE_LIST; }
static const char *page_name(large_dashboard_page_t p, void *unused)
{
    (void)unused; assert(on_ui && p == LARGE_DASHBOARD_PAGE_LIST); return "LIST";
}
static const sv_host_task_t *get_task(uint8_t index, void *unused)
{
    (void)unused; assert(on_ui && index < task_count); return &tasks[index];
}
bool large_dashboard_get_motion_inspection(large_dashboard_motion_inspection_t *out)
{
    assert(on_ui);
    *out = (large_dashboard_motion_inspection_t){.focus_index = 7, .selection_y = 123, .motion_digest = 42};
    return motion_ready;
}

/* List and animation queries should not be distributed to input, write operations, or display performance diagnostics. */
static void unexpected(void *ctx) { (void)ctx; abort(); }
static void set_page(large_dashboard_page_t p, void *c) { (void)p; unexpected(c); }
static void set_focus(uint8_t f, void *c) { (void)f; unexpected(c); }
static void scroll_by(int32_t d, void *c) { (void)d; unexpected(c); }
static bool detail(sv_detail_interaction_t *o, void *c) { (void)o; unexpected(c); return false; }
void slashvibe_action_input_port_snapshot(slashvibe_action_input_port_snapshot_t *out) { unexpected(out); }
esp_err_t slashvibe_key_command_handle(const char *a, const slashvibe_key_command_io_t *i, void *c)
{ (void)a; (void)i; unexpected(c); return ESP_ERR_INVALID_STATE; }
esp_err_t slashvibe_dashboard_command_handle_debug(const char *a, const slashvibe_dashboard_command_io_t *i, void *c)
{ (void)a; (void)i; unexpected(c); return ESP_ERR_INVALID_STATE; }

static esp_err_t query(const char *cmd)
{
    static const slashvibe_dashboard_command_ops_t dashboard = {
        .set_page = set_page, .get_page = get_page, .page_name = page_name,
        .next_page = unexpected, .prev_page = unexpected, .focus_next = unexpected, .focus_prev = unexpected,
        .focus_set = set_focus, .get_focus = get_focus, .get_count = get_count, .get_task = get_task,
        .open_detail = unexpected, .scroll_by = scroll_by, .scroll_to_top = unexpected, .scroll_to_bottom = unexpected,
        .get_scroll_y = get_scroll, .get_detail_interaction = detail,
    };
    static const slashvibe_ui_command_io_t ui = {
        .emit = send_line, .connection_generation = request_generation, .reply_bound = bound_line,
    };
    static const sv_dashboard_debug_io_t io = {.output = {.emit = send_line}, .ui = &ui};
    static const slashvibe_ui_command_ops_t ui_ops = {.dashboard = &dashboard};
    static const sv_dashboard_debug_ops_t ops = {.ui = &ui_ops};
    received_count = 0;
    return slashvibe_debug_command_handle_ui(cmd, &io, &ops, NULL);
}

static void fill_text(char *out, size_t size)
{
    /* Fill in the UTF-8 field and keep the command processing requirements for line breaks and quotes. */
    memset(out, 'z', size - 1);
    memcpy(out, "起\"\r\n", 6);
    memcpy(out + size - 4, "终", 4);
}

static void test_snapshot(void)
{
    task_count = SLASHVIBE_APP_MAX_TASKS;
    focus = task_count - 1;
    for(uint8_t i = 0; i < task_count; ++i) {
        tasks[i].has_task = true;
        tasks[i].task_id = 100 + i;
        tasks[i].provider = SV_HOST_PROVIDER_CURSOR;
        tasks[i].state = SV_HOST_TASK_APPROVE;
        fill_text(tasks[i].title, sizeof(tasks[i].title));
        fill_text(tasks[i].progress_text, sizeof(tasks[i].progress_text));
    }
    char title[sizeof(tasks[0].title)], progress[sizeof(tasks[0].progress_text)];
    strcpy(title, tasks[0].title);
    strcpy(progress, tasks[0].progress_text);
    memcpy(title + 3, "   ", 3);
    memcpy(progress + 3, "   ", 3);
    change_after_header = true;
    assert(query("UI tAsK    lIsT") == ESP_OK);
    change_after_header = false;
    assert(received_count == SLASHVIBE_APP_MAX_TASKS + 2);
    assert(strcmp(received[0], "SVDBG:UI TASK LIST count=8 focus=7") == 0);
    for(unsigned i = 0; i < SLASHVIBE_APP_MAX_TASKS; ++i) {
        char expected[320];
        int n = snprintf(expected, sizeof(expected), "SVDBG:UI TASK %u selected=%u provider=\"Cursor Agent\" state=APPROVE progress=\"%s\" title=\"%s\"",
                         i, i == 7, progress, title);
        assert(n > 240 && (size_t)n < sizeof(expected));
        assert(strcmp(received[i + 1], expected) == 0);
    }
    assert(strcmp(received[9], "SVDBG:UI STATUS page=LIST(0) focus=7 count=8 scroll_y=19 task_id=107") == 0);
    assert(query("UI TASK LIST") == ESP_OK && received_count == 2);
    assert(strcmp(received[0], "SVDBG:UI TASK LIST count=0 focus=0") == 0);
}

static void test_timeouts(void)
{
    skip_worker = true;
    assert(query("UI TASK LIST") == ESP_ERR_TIMEOUT && received_count == 1);
    assert(!slashvibe_input_command_runtime_process_pending());
    skip_worker = false;
    stall_worker = true;
    assert(query("UI TASK LIST") == ESP_ERR_TIMEOUT && received_count == 1);
    assert(query("UI TASK LIST") == ESP_ERR_TIMEOUT && received_count == 1);
    atomic_store(&release_capture, true);
    assert(pthread_join(worker, NULL) == 0);
    stall_worker = false;
    assert(query("UI TASK LIST") == ESP_OK && received_count == 2);
    assert(!slashvibe_input_command_runtime_has_pending());
}

static void test_connection_and_motion(void)
{
    reconnect_after_header = true;
    assert(query("UI TASK LIST") == ESP_ERR_INVALID_STATE && received_count == 1);
    assert(stale_writes == 2); /* Both the footer and the failure confirmation messages use the original level. */
    reconnect_after_header = false;
    batch_generation = live_generation;
    motion_ready = true;
    assert(query("UI MOTION") == ESP_OK && received_count == 1);
    assert(strcmp(received[0], "SVDBG:UI MOTION focus=7 selection_y=123 transfer=0 focus_q16=0 page_q16=0 logical=0 animated=0 digest=42") == 0);
    motion_ready = false;
    assert(query("UI MOTION") == ESP_ERR_INVALID_STATE && received_count == 0);
    motion_ready = true;
    ++live_generation;
    assert(query("UI MOTION") == ESP_ERR_INVALID_STATE && received_count == 0);
    batch_generation = live_generation;
    assert(query("UI HELP") == ESP_OK && received_count == 1);
    assert(strstr(received[0], "TASK LIST") && !strstr(received[0], "TASK <"));
}

static void test_list_syntax(void)
{
    char raw[160] = "UI TASK";
    /* The 95-byte command slot does not contain an outer "UI", allowing the LIST to end at the truncation point. */
    memset(raw + 7, ' ', 87);
    strcpy(raw + 94, "LISTignored");
    assert(query(raw) == ESP_OK && received_count == 2);
    strcpy(raw + 94, " LIST");
    assert(query(raw) == ESP_ERR_INVALID_STATE && received_count == 1); /* Only queries are allowed. Queries that are rejected during screen off mode should be removed. */
    assert(query("UI TASK LIST ") == ESP_ERR_INVALID_STATE && received_count == 1);
    assert(query("UI    TaSk LIST") == ESP_OK && received_count == 2);
}

int main(void)
{
    caller = pthread_self();
    test_snapshot();
    test_timeouts();
    test_connection_and_motion();
    test_list_syntax();
    puts("Dashboard snapshot and motion query checks passed");
    return 0;
}
