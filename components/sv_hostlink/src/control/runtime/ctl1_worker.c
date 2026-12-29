#include "hostlink/ctl1_worker.h"

#include <string.h>
#include "hostlink/ctl1_cdc.h"
#include "usb_cdc_runtime.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include "ctl1_tx_commands.h"
#if SV_CTL1_TX_CONTROL_ENABLED
#include "ctl1_streaming_session.h"
#endif
#if SV_CTL1_TX_CONTROL_ENABLED || SV_CTL1_TX_USB_ENABLED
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

bool sv_ctl1_tx_command_active(void)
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
        *deadline_ms = binding.started_ms + binding.timeout_ms;
    }
    taskEXIT_CRITICAL(&lock);
    return active;
}

void sv_ctl1_worker_run_one(void)
{
    taskENTER_CRITICAL(&lock);
#if SV_CTL1_TX_CONTROL_ENABLED
    if (phase == CLEANUP) {
        taskEXIT_CRITICAL(&lock);
        sv_ctl1_streaming_cleanup();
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
    else if(usb_ctl1_now_ms() - binding.started_ms >= binding.timeout_ms) code = "timeout";
    else {
        sv_ctl1_value_t args = {arguments, strlen(arguments)};
        code = operation->handle(&device, args, body, sizeof(body));
    }
    uint32_t now = usb_ctl1_now_ms();
    taskENTER_CRITICAL(&lock);
    if (s_read_only && now - binding.started_ms >= binding.timeout_ms) {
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

#if SV_CTL1_TX_CONTROL_ENABLED || SV_CTL1_TX_USB_ENABLED
static bool tx_command_blocked(void)
{
    slashvibe_ac710_pair_runtime_status_t pair;
    slashvibe_ac710_pair_runtime_get_status(&pair);
    const sv_hostlink_maintenance_platform_t *maintenance = sv_hostlink_maintenance_platform();
    return !maintenance->controller_command_active || maintenance->controller_command_active() ||
           pair.active || slashvibe_rx_uart_ota_bridge_is_active() ||
           slashvibe_tx_usb_ota_bridge_is_active() || usb_ota_session_runtime_is_active();
}
#endif

#if SV_CTL1_TX_CONTROL_ENABLED
void sv_ctl1_streaming_poll_cleanup(void)
{
    if (!worker || !sv_ctl1_streaming_cleanup_due() || tx_command_blocked()) {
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

static const char *start(const sv_ctl1_device_t *d, const sv_ctl1_method_t *method,
                         sv_ctl1_ticket_t *ticket, sv_ctl1_value_t args)
{
    if(args.size >= sizeof(arguments)) return "too_large";
    /* start has a single caller: the existing CDC reader. */
#if SV_CTL1_TX_USB_ENABLED
    if (method->handle == sv_ctl1_tx_usb_exchange &&
        !sv_ctl1_tx_usb_timeout(args, &ticket->timeout_ms)) {
        return "invalid_argument";
    }
#endif
#if SV_CTL1_TX_CONTROL_ENABLED
    if (sv_ctl1_streaming_cleanup_pending()) {
        sv_ctl1_streaming_poll_cleanup();
        return "busy";
    }
#endif
#if SV_CTL1_TX_CONTROL_ENABLED || SV_CTL1_TX_USB_ENABLED
    if (strcmp(method->target, "TX") == 0 && tx_command_blocked()) {
        return "busy";
    }
#endif
    if(!worker) {
        worker = xTaskCreateStatic(worker_main, "control_message", sizeof(stack), NULL, 3,
                                   stack, &task_storage);
        if(!worker) return "unavailable";
    }
#if SV_CTL1_TX_CONTROL_ENABLED
    const bool read_only = sv_ctl1_tx_is_query(method->handle);
#endif
    taskENTER_CRITICAL(&lock);
    if(phase != IDLE) {
        taskEXIT_CRITICAL(&lock);
        return "busy";
    }
    binding = *ticket;
    device = *d;
    operation = method;
#if SV_CTL1_TX_CONTROL_ENABLED
    s_read_only = read_only;
    sv_ctl1_streaming_bind_command(binding.generation);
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
#if SV_CTL1_TX_CONTROL_ENABLED
    /* An expired first OPEN cannot grant access. The session decides whether
     * a repeated OPEN retains an existing subscription. */
    if (operation->handle == sv_ctl1_imu_stream_open &&
        (!*code || !strcmp(*code, "outcome_unknown"))) {
        bool uncertain = *code || finished_ms - binding.started_ms >= binding.timeout_ms;
        sv_ctl1_streaming_note_open_result(binding.id, uncertain);
    } else if (operation->handle == sv_ctl1_imu_stream_close && !*code) {
        sv_ctl1_streaming_reset_imu_delivery();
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
#if SV_CTL1_TX_CONTROL_ENABLED
        if (may_have_run && operation->handle == sv_ctl1_imu_stream_open) {
            sv_ctl1_streaming_note_open_result(binding.id, true);
        }
#endif
        phase = (phase == RUNNING || phase == ABANDONED) ? ABANDONED : IDLE;
    }
    taskEXIT_CRITICAL(&lock);
    return may_have_run;
}

const sv_ctl1_worker_t sv_ctl1_action_worker = {.start = start, .take = take, .abandon = abandon};
