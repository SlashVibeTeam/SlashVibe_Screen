#include "hostlink/ctl1_worker.h"

#include <string.h>
#include "hostlink/ctl1_cdc.h"
#include "usb_cdc_runtime.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
#include "ctl1_v7.h"
#include "ctl1_mode.h"
#include "sv_hostlink_maintenance.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "usb_ota_session_runtime.h"
#endif

typedef enum { IDLE, QUEUED, RUNNING, ABANDONED, DONE, CLEANUP } phase_t;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static phase_t phase;
static sv_ctl1_ticket_t binding;
static sv_ctl1_device_t device;
static const sv_ctl1_method_t *operation;
static char arguments[SV_CTL1_JSON_MAX + 1];
static char body[SV_CTL1_JSON_MAX + 1];
static const char *terminal_error;
static uint32_t finished_ms;
static bool s_read_only;
static TaskHandle_t worker;
static StaticTask_t task_storage;
static StackType_t stack[6144 / sizeof(StackType_t)];

static bool matches(sv_ctl1_ticket_t ticket)
{
    return binding.id == ticket.id && binding.generation == ticket.generation;
}

bool sv_ctl1_tx_active(void)
{
    taskENTER_CRITICAL(&lock);
    bool active = phase == CLEANUP || (phase != IDLE && strcmp(operation->target, "TX") == 0);
    taskEXIT_CRITICAL(&lock);
    return active;
}

bool sv_ctl1_worker_ticket(sv_ctl1_ticket_t *ticket, uint32_t *deadline_ms)
{
    taskENTER_CRITICAL(&lock);
    bool active = phase == RUNNING;
    if (active) {
        *ticket = binding;
        *deadline_ms = binding.started_ms + operation->timeout_ms;
    }
    taskEXIT_CRITICAL(&lock);
    return active;
}

void sv_ctl1_worker_run_one(void)
{
    taskENTER_CRITICAL(&lock);
#if SV_CTL1_V7_TX
    if (phase == CLEANUP) {
        taskEXIT_CRITICAL(&lock);
        sv_ctl1_mode_cleanup();
        taskENTER_CRITICAL(&lock);
        phase = IDLE;
        taskEXIT_CRITICAL(&lock);
        return;
    }
#endif
    if(phase != QUEUED) {
        taskEXIT_CRITICAL(&lock);
        return;
    }
    phase = RUNNING;
    taskEXIT_CRITICAL(&lock);

    const char *code;
    if(usb_cdc_runtime_connection_generation() != binding.generation) code = "unavailable";
    else if(usb_ctl1_now_ms() - binding.started_ms >= operation->timeout_ms) code = "timeout";
    else {
        sv_ctl1_value_t args = {arguments, strlen(arguments)};
        code = operation->handle(&device, args, body, sizeof(body));
    }
    uint32_t now = usb_ctl1_now_ms();
    taskENTER_CRITICAL(&lock);
    if (s_read_only && now - binding.started_ms >= operation->timeout_ms) {
        code = "timeout";
    }
    terminal_error = code;
    finished_ms = now;
    phase = phase == ABANDONED ? IDLE : DONE;
    taskEXIT_CRITICAL(&lock);
}

static void worker_main(void *unused)
{
    (void)unused;
    for(;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        sv_ctl1_worker_run_one();
    }
}

#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
static bool tx_busy(void)
{
    slashvibe_ac710_pair_runtime_status_t pair;
    slashvibe_ac710_pair_runtime_get_status(&pair);
    const sv_hostlink_maintenance_platform_t *maintenance = sv_hostlink_maintenance_platform();
    return !maintenance->settings_command_active || maintenance->settings_command_active() ||
           pair.active || slashvibe_rx_uart_ota_bridge_is_active() ||
           slashvibe_tx_usb_ota_bridge_is_active() || usb_ota_session_runtime_is_active();
}

#if SV_CTL1_V7_TX
void sv_ctl1_mode_poll(void)
{
    if (!worker || !sv_ctl1_mode_due() || tx_busy()) {
        return;
    }
    taskENTER_CRITICAL(&lock);
    bool schedule = phase == IDLE;
    if (schedule) {
        phase = CLEANUP;
    }
    taskEXIT_CRITICAL(&lock);
    if (schedule) {
        xTaskNotifyGive(worker);
    }
}
#endif
#endif

static const char *start(const sv_ctl1_device_t *d, const sv_ctl1_method_t *method,
                         sv_ctl1_ticket_t ticket, sv_ctl1_value_t args)
{
    if(args.size >= sizeof(arguments)) return "too_large";
    /* start has a single caller: the existing CDC reader. */
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
#if SV_CTL1_V7_TX
    if (sv_ctl1_mode_pending()) {
        sv_ctl1_mode_poll();
        return "busy";
    }
#endif
    if (strcmp(method->target, "TX") == 0 && tx_busy()) {
        return "busy";
    }
#endif
    if(!worker) {
        worker = xTaskCreateStatic(worker_main, "control_message", sizeof(stack), NULL, 3,
                                   stack, &task_storage);
        if(!worker) return "unavailable";
    }
    taskENTER_CRITICAL(&lock);
    if(phase != IDLE) {
        taskEXIT_CRITICAL(&lock);
        return "busy";
    }
    binding = ticket;
    device = *d;
    operation = method;
#if SV_CTL1_V7_TX
    s_read_only = sv_ctl1_tx_is_query(method->handle);
    sv_ctl1_mode_bind(ticket.generation);
#endif
    memcpy(arguments, args.text, args.size);
    arguments[args.size] = 0;
    body[0] = 0;
    phase = QUEUED;
    taskEXIT_CRITICAL(&lock);
    xTaskNotifyGive(worker);
    return NULL;
}

static bool take(sv_ctl1_ticket_t ticket, char *out, size_t size, const char **code, uint32_t *finished)
{
    taskENTER_CRITICAL(&lock);
    if(phase != DONE || !matches(ticket)) {
        taskEXIT_CRITICAL(&lock);
        return false;
    }
    size_t length = strlen(body);
    *code = terminal_error;
    if(length >= size) *code = "too_large";
    else memcpy(out, body, length + 1);
    *finished = finished_ms;
#if SV_CTL1_V7_TX
    /* An OPEN that finished too late may already have enabled the UART feed.
     * No samples are authorized until the host gets a new successful OPEN. */
    if (operation->handle == sv_ctl1_tx_open &&
        (!*code || !strcmp(*code, "outcome_unknown"))) {
        bool uncertain = *code || finished_ms - binding.started_ms >= operation->timeout_ms;
        sv_ctl1_mode_await_open(uncertain ? 0 : binding.id, uncertain);
    } else if (operation->handle == sv_ctl1_tx_close && !*code) {
        sv_ctl1_mode_await_open(0, false);
    }
#endif
    phase = IDLE;
    taskEXIT_CRITICAL(&lock);
    return true;
}

static bool abandon(sv_ctl1_ticket_t ticket)
{
    taskENTER_CRITICAL(&lock);
    bool may_have_run = false;
    if(matches(ticket)) {
        may_have_run = !s_read_only && (phase == RUNNING || phase == DONE || phase == ABANDONED);
#if SV_CTL1_V7_TX
        if (may_have_run && operation->handle == sv_ctl1_tx_open) {
            sv_ctl1_mode_await_open(0, true);
        }
#endif
        phase = (phase == RUNNING || phase == ABANDONED) ? ABANDONED : IDLE;
    }
    taskEXIT_CRITICAL(&lock);
    return may_have_run;
}

const sv_ctl1_worker_t sv_ctl1_action_worker = {.start = start, .take = take, .abandon = abandon};
