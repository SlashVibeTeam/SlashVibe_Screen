#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "freertos/task.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_input_command_runtime.h"
#include "slashvibe_ui_command_dashboard.h"

typedef struct {
    const char *status;
    bool key;
    atomic_bool hold_caller;
    atomic_bool caller_waiting;
    atomic_bool hold_handler;
    atomic_bool handler_started;
    unsigned executions;
    unsigned replies;
    esp_err_t result;
} command_t;

static _Thread_local command_t *submitting;
static atomic_uint host_generation = 1;
static _Atomic(slashvibe_host_display_state_t) display_state = SLASHVIBE_HOST_DISPLAY_AWAKE;
static atomic_uint extra_ticks;

bool large_dashboard_get_motion_inspection(large_dashboard_motion_inspection_t *out)
{
    (void)out;
    assert(false);
    return false;
}

static void yield_thread(void)
{
    const struct timespec delay = {.tv_nsec = 100000};
    nanosleep(&delay, NULL);
}

static void await_flag(atomic_bool *flag)
{
    while(!atomic_load(flag)) yield_thread();
}

TickType_t xTaskGetTickCount(void)
{
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (TickType_t)((uint64_t)now.tv_sec * 1000U + now.tv_nsec / 1000000) +
           atomic_load(&extra_ticks);
}

void vTaskDelay(TickType_t delay)
{
    /* The simulated submission thread is scheduled to be executed, allowing the UI to finish before another submitter can compete. */
    if(submitting != NULL) {
        atomic_store(&submitting->caller_waiting, true);
        while(atomic_load(&submitting->hold_caller)) yield_thread();
    }
    const struct timespec interval = {
        .tv_sec = delay / 1000,
        .tv_nsec = (long)(delay % 1000) * 1000000,
    };
    nanosleep(&interval, NULL);
}

bool slashvibe_hostlink_get_host_display_state(slashvibe_host_display_state_snapshot_t *out)
{
    *out = (slashvibe_host_display_state_snapshot_t){
        .state = atomic_load(&display_state),
        .session_generation = atomic_load(&host_generation),
    };
    return out->state != SLASHVIBE_HOST_DISPLAY_UNKNOWN;
}

esp_err_t slashvibe_key_command_handle(const char *arg, const slashvibe_key_command_io_t *io, void *ctx)
{
    command_t *command = ctx;
    (void)io;
    assert(strcmp(arg, "ENTER") == 0 && submitting == NULL);
    ++command->executions;
    return ESP_OK;
}

esp_err_t slashvibe_ui_command_handle_dashboard(const char *arg, const slashvibe_ui_command_io_t *io,
                                                const slashvibe_ui_command_ops_t *ops, void *ctx)
{
    (void)ops;
    command_t *command = ctx;
    assert(strcmp(arg, "STATUS") == 0 && submitting == NULL);
    ++command->executions;
    atomic_store(&command->handler_started, true);
    while(atomic_load(&command->hold_handler)) yield_thread();
    io->emit(command->status, ctx);
    return ESP_OK;
}

static void reply(const char *line, void *ctx)
{
    command_t *command = ctx;
    assert(submitting == command);
    assert(strcmp(line, command->status) == 0);
    ++command->replies;
}

static void *submit(void *arg)
{
    command_t *command = arg;
    submitting = command;
    const slashvibe_ui_command_io_t io = {.emit = reply};
    command->result = command->key ?
        slashvibe_input_command_runtime_submit_key("ENTER", NULL, command) :
        slashvibe_input_command_runtime_submit_ui("STATUS", &io, NULL, command);
    submitting = NULL;
    return NULL;
}

static void *process_one(void *unused)
{
    (void)unused;
    while(!slashvibe_input_command_runtime_process_pending()) yield_thread();
    return NULL;
}

static pthread_t launch(void *(*function)(void *), void *arg)
{
    pthread_t thread;
    assert(pthread_create(&thread, NULL, function, arg) == 0);
    return thread;
}

static void join(pthread_t thread)
{
    assert(pthread_join(thread, NULL) == 0);
}

static atomic_bool start_concurrently;
static atomic_bool stop_ui;

static void *submit_until_accepted(void *arg)
{
    command_t *command = arg;
    await_flag(&start_concurrently);
    do {
        submit(command);
        if(command->result == ESP_ERR_TIMEOUT) yield_thread();
    } while(command->result == ESP_ERR_TIMEOUT);
    return NULL;
}

static void *run_ui(void *unused)
{
    (void)unused;
    await_flag(&start_concurrently);
    while(!atomic_load(&stop_ui)) {
        if(!slashvibe_input_command_runtime_process_pending()) yield_thread();
    }
    return NULL;
}

static void check_concurrent_first_submissions(void)
{
    command_t commands[] = {
        {.status = "SVDBG:UI STATUS A"}, {.status = "SVDBG:UI STATUS B"},
        {.status = "SVDBG:UI STATUS C"}, {.status = "SVDBG:UI STATUS D"},
    };
    pthread_t senders[sizeof(commands) / sizeof(commands[0])];
    pthread_t ui = launch(run_ui, NULL);
    for(size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        senders[i] = launch(submit_until_accepted, &commands[i]);
    }
    atomic_store(&start_concurrently, true);
    for(size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        join(senders[i]);
        assert(commands[i].result == ESP_OK && commands[i].executions == 1 && commands[i].replies == 1);
    }
    atomic_store(&stop_ui, true);
    join(ui);
}

static void check_completed_reply_ownership(void)
{
    command_t first = {.status = "SVDBG:UI STATUS first", .hold_caller = true};
    command_t second = {.status = "SVDBG:UI STATUS second"};
    pthread_t sender = launch(submit, &first);
    await_flag(&first.caller_waiting);
    assert(slashvibe_input_command_runtime_has_pending());
    assert(slashvibe_input_command_runtime_process_pending());
    submit(&second);
    assert(second.result == ESP_ERR_TIMEOUT && second.replies == 0 && second.executions == 0);
    atomic_store(&first.hold_caller, false);
    join(sender);
    assert(first.result == ESP_OK && first.executions == 1 && first.replies == 1);
    pthread_t ui = launch(process_one, NULL);
    submit(&second);
    join(ui);
    assert(second.result == ESP_OK && second.executions == 1 && second.replies == 1);
}

static void check_expired_requests(void)
{
    command_t queued = {.key = true};
    pthread_t sender = launch(submit, &queued);
    await_flag(&queued.caller_waiting);
    atomic_fetch_add(&extra_ticks, 5000);
    join(sender);
    assert(queued.result == ESP_ERR_TIMEOUT && queued.executions == 0);
    assert(!slashvibe_input_command_runtime_process_pending());

    command_t slow = {.status = "SVDBG:UI STATUS expired", .hold_handler = true};
    sender = launch(submit, &slow);
    pthread_t ui = launch(process_one, NULL);
    await_flag(&slow.handler_started);
    atomic_fetch_add(&extra_ticks, 5000);
    join(sender);
    assert(slow.result == ESP_ERR_TIMEOUT && slow.replies == 0);
    command_t next = {.status = "SVDBG:UI STATUS current"};
    submit(&next);
    assert(next.result == ESP_ERR_TIMEOUT && next.executions == 0 && next.replies == 0);
    atomic_store(&slow.hold_handler, false);
    join(ui);
    assert(slow.executions == 1 && slow.replies == 0);
    ui = launch(process_one, NULL);
    submit(&next);
    join(ui);
    assert(next.result == ESP_OK && next.executions == 1 && next.replies == 1);
}

static void reject_key_across_generation(slashvibe_host_display_state_t state)
{
    command_t key = {.key = true};
    atomic_store(&display_state, state);
    pthread_t sender = launch(submit, &key);
    await_flag(&key.caller_waiting);
    atomic_fetch_add(&host_generation, 1);
    assert(slashvibe_input_command_runtime_process_pending());
    join(sender);
    assert(key.result == ESP_ERR_INVALID_STATE && key.executions == 0);
}

static void check_display_barrier(void)
{
    reject_key_across_generation(SLASHVIBE_HOST_DISPLAY_AWAKE);
    reject_key_across_generation(SLASHVIBE_HOST_DISPLAY_UNKNOWN);
    command_t key = {.key = true};
    atomic_store(&display_state, SLASHVIBE_HOST_DISPLAY_ASLEEP);
    submit(&key);
    assert(key.result == ESP_ERR_INVALID_STATE && key.executions == 0);
    command_t status = {.status = "SVDBG:UI STATUS asleep"};
    pthread_t ui = launch(process_one, NULL);
    submit(&status);
    join(ui);
    assert(status.result == ESP_OK && status.replies == 1);
    atomic_store(&display_state, SLASHVIBE_HOST_DISPLAY_UNKNOWN);
    ui = launch(process_one, NULL);
    submit(&key);
    join(ui);
    assert(key.result == ESP_OK && key.executions == 1);
}

int main(void)
{
    alarm(15);
    check_concurrent_first_submissions();
    assert(!slashvibe_input_command_runtime_has_pending());
    assert(!slashvibe_input_command_runtime_process_pending());
    check_completed_reply_ownership();
    check_expired_requests();
    check_display_barrier();
    assert(!slashvibe_input_command_runtime_has_pending());
    puts("Dashboard command concurrency checks passed");
    return 0;
}
