#include "hostlink/ctl1_worker.h"

#include <string.h>
#include "hostlink/ctl1_cdc.h"
#include "usb_cdc_runtime.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

typedef enum { IDLE, QUEUED, RUNNING, ABANDONED, DONE } phase_t;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static phase_t phase;
static sv_ctl1_ticket_t binding;
static sv_ctl1_device_t device;
static const sv_ctl1_method_t *operation;
static char arguments[SV_CTL1_JSON_MAX + 1];
static char body[SV_CTL1_JSON_MAX + 1];
static const char *terminal_error;
static uint32_t finished_ms;
static TaskHandle_t worker;
static StaticTask_t task_storage;
static StackType_t stack[6144 / sizeof(StackType_t)];

static bool matches(sv_ctl1_ticket_t ticket)
{
    return binding.id == ticket.id && binding.generation == ticket.generation;
}

void sv_ctl1_worker_run_one(void)
{
    taskENTER_CRITICAL(&lock);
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

static const char *start(const sv_ctl1_device_t *d, const sv_ctl1_method_t *method,
                         sv_ctl1_ticket_t ticket, sv_ctl1_value_t args)
{
    if(args.size >= sizeof(arguments)) return "too_large";
    /* start has a single caller: the existing CDC reader. */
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
    phase = IDLE;
    taskEXIT_CRITICAL(&lock);
    return true;
}

static bool abandon(sv_ctl1_ticket_t ticket)
{
    taskENTER_CRITICAL(&lock);
    bool may_have_run = false;
    if(matches(ticket)) {
        may_have_run = phase == RUNNING || phase == DONE || phase == ABANDONED;
        phase = (phase == RUNNING || phase == ABANDONED) ? ABANDONED : IDLE;
    }
    taskEXIT_CRITICAL(&lock);
    return may_have_run;
}

const sv_ctl1_worker_t sv_ctl1_action_worker = {.start = start, .take = take, .abandon = abandon};
