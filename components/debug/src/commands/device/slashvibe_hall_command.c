#include "slashvibe_hall_command.h"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
#include "hostlink/ctl1_worker.h"
#endif
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_debug_command.h"
#include "slashvibe_mic_control_runtime.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "usb_cdc_runtime.h"
#include "usb_ota_session_runtime.h"

enum {
    HALL_BUDGET_MS = 1000,
    HALL_REPLY_RESERVE_MS = 100,
    HALL_WORKER_STACK_BYTES = 4096,
};

typedef enum {
    HALL_QUERY = SLASHVIBE_REMOTE_QUERY,
    HALL_START = SLASHVIBE_REMOTE_START,
    HALL_RANGE = SLASHVIBE_REMOTE_RANGE,
    HALL_STREAM = SLASHVIBE_REMOTE_STREAM,
    HALL_LED = SLASHVIBE_REMOTE_LED,
    HALL_CANCEL,
    HALL_SAMPLE,
    HALL_INVALID,
} hall_operation_t;

static const char *const hall_names[] = {
    [HALL_QUERY] = "QUERY", [HALL_START] = "START", [HALL_RANGE] = "RANGE",
    [HALL_STREAM] = "STREAM", [HALL_LED] = "LED", [HALL_CANCEL] = "CANCEL",
    [HALL_SAMPLE] = "SAMPLE", [HALL_INVALID] = "INVALID",
};

typedef struct {
    hall_operation_t op;
    uint16_t value;
    uint32_t generation;
    uint32_t deadline_ms;
    slashvibe_debug_command_emit_cb_t emit;
    slashvibe_debug_hall_reply_cb_t reply;
    void *context;
} hall_request_t;

/* CDC owns admission and delivery. The notified worker owns the result until
 * it publishes done under the lock. Even an expired slot stays leased until then. */
static hall_request_t s_hall_request;
static bool s_hall_in_use;
static bool s_hall_answered;
static char s_hall_reply_line[512];
static slashvibe_mic_remote_snapshot_t s_hall_snapshot;
static esp_err_t s_hall_result;
static bool s_hall_done;
static portMUX_TYPE s_hall_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_hall_worker;
static StaticTask_t s_hall_worker_state;
static StackType_t s_hall_worker_stack[HALL_WORKER_STACK_BYTES / sizeof(StackType_t)];

static uint32_t hall_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool hall_connection_current(uint32_t generation)
{
    return usb_cdc_runtime_connection_generation() == generation;
}

static hall_operation_t parse_operation(const char *arg, uint16_t *value)
{
    if (!arg) return HALL_INVALID;
    if (!strcmp(arg, "QUERY")) return HALL_QUERY;
    if (!strcmp(arg, "CANCEL")) return HALL_CANCEL;
    if (!strcmp(arg, "SAMPLE")) return HALL_SAMPLE;
    if (!strcmp(arg, "START")) {
        *value = SLASHVIBE_REMOTE_KEEP_RANGE;
        return HALL_START;
    }
    const char *space = strchr(arg, ' ');
    if (!space || !space[1] || strlen(space + 1) > 4) return HALL_INVALID;
    uint16_t parsed = 0;
    for (const char *p = space + 1; *p; ++p) {
        if (*p < '0' || *p > '9') return HALL_INVALID;
        parsed = parsed * 10 + (uint16_t)(*p - '0');
    }
    for (hall_operation_t op = HALL_START; op <= HALL_LED; ++op) {
        if (strlen(hall_names[op]) == (size_t)(space - arg) &&
            !strncmp(arg, hall_names[op], (size_t)(space - arg))) {
            *value = parsed;
            return parsed <= 3290 ? op : HALL_INVALID;
        }
    }
    return HALL_INVALID;
}

static bool maintenance_active(void)
{
    slashvibe_ac710_pair_runtime_status_t pair;
    slashvibe_ac710_pair_runtime_get_status(&pair);
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    if (sv_ctl1_tx_active()) {
        return true;
    }
#endif
    return pair.active || slashvibe_rx_uart_ota_bridge_is_active() || usb_ota_session_runtime_is_active() ||
           slashvibe_tx_usb_ota_bridge_is_active();
}

bool slashvibe_hall_command_active(void)
{
    /* A new blocking maintenance command must also leave room for the pending reply. */
    return s_hall_in_use || slashvibe_mic_control_hall_active();
}

static void format_reply(char *line, size_t size, hall_operation_t op, esp_err_t result,
                         const slashvibe_mic_remote_snapshot_t *snapshot, uint32_t age_ms)
{
    if (result != ESP_OK) {
        snprintf(line, size, "SVDBG:HALL op=%s transport=%s", hall_names[op], esp_err_to_name(result));
        return;
    }
    snprintf(line, size,
        "SVDBG:HALL op=%s transport=ESP_OK transaction=%u result=%u state=%u calibrated=%u sample_valid=%u position=%u"
        " version=%u flags=%u normalized_mv=%u baseline_mv=%u range_mv=%u physical_mv=%u raw_adc=%u supply_mv=%u"
        " sample_sequence=%u device_time_ms=%lu received_ms=%lu age_ms=%lu",
        hall_names[op], (unsigned)snapshot->hall.transaction, (unsigned)snapshot->hall.result,
        (unsigned)snapshot->hall.state, snapshot->hall.calibrated, snapshot->hall.sample_valid,
        (unsigned)snapshot->hall.position, op == HALL_CANCEL ? 1u : 2u,
        snapshot->flags, snapshot->normalized_mv, snapshot->baseline_mv, snapshot->range_mv,
        snapshot->physical_mv, snapshot->raw_adc, snapshot->supply_mv, snapshot->sample_sequence,
        (unsigned long)snapshot->device_time_ms, (unsigned long)snapshot->received_ms, (unsigned long)age_ms);
}

static void hall_worker_step(void)
{
    const hall_request_t *request = &s_hall_request;
    esp_err_t result;
    const slashvibe_mic_exchange_context_t exchange = {
        .deadline_ms = request->deadline_ms - HALL_REPLY_RESERVE_MS,
        .connection_generation = request->generation,
        .is_current = hall_connection_current,
    };
    if (!hall_connection_current(request->generation)) {
        result = ESP_ERR_INVALID_STATE;
    } else if ((int32_t)(exchange.deadline_ms - hall_now_ms()) <= 0) {
        result = ESP_ERR_TIMEOUT;
    } else if (request->op == HALL_CANCEL) {
        result = slashvibe_mic_control_hall_exchange(SLASHVIBE_MIC_HALL_CANCEL, &exchange,
                                                     &s_hall_snapshot.hall);
    } else {
        result = slashvibe_mic_control_remote_exchange((uint8_t)request->op, request->value,
                                                       &exchange, &s_hall_snapshot);
    }
    portENTER_CRITICAL(&s_hall_lock);
    s_hall_result = result;
    s_hall_done = true;
    portEXIT_CRITICAL(&s_hall_lock);
}

static void hall_worker(void *arg)
{
    (void)arg;
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY)) hall_worker_step();
    }
}

void slashvibe_hall_command_poll(void)
{
    if (!s_hall_in_use) return;
    portENTER_CRITICAL(&s_hall_lock);
    const bool done = s_hall_done;
    const esp_err_t result = s_hall_result;
    portEXIT_CRITICAL(&s_hall_lock);

    const hall_request_t *request = &s_hall_request;
    const int32_t remaining = (int32_t)(request->deadline_ms - hall_now_ms());
    if (!hall_connection_current(request->generation)) s_hall_answered = true;
    if (!s_hall_answered && (done || remaining <= HALL_REPLY_RESERVE_MS)) {
        if (!s_hall_reply_line[0]) {
            format_reply(s_hall_reply_line, sizeof(s_hall_reply_line), request->op,
                         done ? result : ESP_ERR_TIMEOUT, &s_hall_snapshot, 0);
        }
        esp_err_t sent = ESP_OK;
        if (remaining <= 0) {
            sent = ESP_ERR_TIMEOUT;
        } else if (request->reply) {
            sent = request->reply(s_hall_reply_line, request->generation, request->context);
            if (sent == ESP_ERR_NOT_FINISHED) return; /* Writer busy, zero bytes queued. */
        } else if (request->emit) {
            request->emit(s_hall_reply_line, request->context);
        }
        if (sent != ESP_OK) ESP_LOGW("hall", "%s reply: %s", hall_names[request->op], esp_err_to_name(sent));
        s_hall_answered = true;
    }
    if (done && s_hall_answered) s_hall_in_use = false;
}

static esp_err_t submit_remote(const hall_request_t *request)
{
    slashvibe_hall_command_poll();
    if (s_hall_in_use) return ESP_ERR_INVALID_STATE;
    if (!s_hall_worker) {
        s_hall_worker = xTaskCreateStatic(hall_worker, "hall_exchange", HALL_WORKER_STACK_BYTES,
                                          NULL, 5, s_hall_worker_stack, &s_hall_worker_state);
        if (!s_hall_worker) return ESP_ERR_NO_MEM;
    }
    s_hall_request = *request;
    memset(&s_hall_snapshot, 0, sizeof(s_hall_snapshot));
    s_hall_done = false;
    s_hall_answered = false;
    s_hall_reply_line[0] = '\0';
    s_hall_in_use = true;
    xTaskNotifyGive(s_hall_worker);
    return ESP_OK;
}

esp_err_t slashvibe_hall_command_run(const char *arg, const slashvibe_debug_command_io_t *io, void *context)
{
    hall_request_t request = {
        .deadline_ms = hall_now_ms() + HALL_BUDGET_MS,
        .generation = usb_cdc_runtime_connection_generation(),
        .emit = io ? io->emit : NULL,
        .reply = io ? io->hall_reply : NULL,
        .context = context,
    };
    request.op = parse_operation(arg, &request.value);
    esp_err_t result;
    slashvibe_mic_remote_snapshot_t snapshot = {0};
    uint32_t age_ms = 0;
    if (request.op == HALL_INVALID || (request.op == HALL_RANGE && !request.value) ||
        ((request.op == HALL_LED || request.op == HALL_STREAM) && request.value > 1)) {
        result = ESP_ERR_INVALID_ARG;
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    } else if (request.op != HALL_QUERY && request.op != HALL_LED) {
        result = ESP_ERR_NOT_SUPPORTED;
#endif
    } else if (maintenance_active()) {
        result = ESP_ERR_INVALID_STATE;
    } else if (request.op == HALL_SAMPLE) {
        result = slashvibe_mic_control_remote_sample(&snapshot, &age_ms);
    } else {
        result = submit_remote(&request);
        if (result == ESP_OK) return ESP_OK;
    }
    char line[512];
    format_reply(line, sizeof(line), request.op, result, &snapshot, age_ms);
    if (request.emit) request.emit(line, context);
    return result;
}
