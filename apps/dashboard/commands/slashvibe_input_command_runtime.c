#include "slashvibe_input_command_runtime.h"

#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "slashvibe_ui_command_dashboard.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_command_parse.h"

enum {
    INPUT_COMMAND_ARG_MAX = 96,
    INPUT_COMMAND_RESPONSE_MAX = 320,
    INPUT_COMMAND_WAIT_MS = 1200,
    INPUT_COMMAND_POLL_MS = 5,
    QUERY_WRITE_TIMEOUT_MS = 100,
};

typedef enum {
    INPUT_COMMAND_KEY,
    INPUT_COMMAND_UI,
    INPUT_COMMAND_TASK_LIST,
    INPUT_COMMAND_MOTION,
} slashvibe_input_command_type_t;

typedef struct {
    slashvibe_input_command_type_t type;
    char arg[INPUT_COMMAND_ARG_MAX];
    slashvibe_key_command_io_t key_io;
    slashvibe_dashboard_command_ops_t dashboard_ops;
    bool has_dashboard_ops;
    bool capture_ui_response;
    void *user_ctx;
    bool host_display_known;
    uint32_t host_display_changed_ms;
    uint32_t host_session_generation;
} slashvibe_input_command_request_t;

/* Accept one command at a time. USB submits it, the UI owns execution, and the original submitter reads the result.
 * The UI releases the slot on an execution timeout. The submitter retracts requests that time out before execution. */
typedef enum {
    SLOT_IDLE,
    SLOT_RESERVED,
    SLOT_QUEUED,
    SLOT_RUNNING,
    SLOT_DONE,
    SLOT_ABANDONED,
} command_slot_state_t;

typedef struct {
    size_t count;
    bool overflow;
    char lines[SLASHVIBE_APP_MAX_TASKS + 2][INPUT_COMMAND_RESPONSE_MAX];
} task_list_reply_t;

/* The UI owns the reply during execution. It hands the reply to the submitter on success or releases it on timeout. */
static task_list_reply_t *s_list_reply;
static _Atomic(command_slot_state_t) s_state = SLOT_IDLE;
static slashvibe_input_command_request_t s_request;
static esp_err_t s_result;
static char s_response[INPUT_COMMAND_RESPONSE_MAX];

static bool transition(command_slot_state_t from, command_slot_state_t to)
{
    return atomic_compare_exchange_strong(&s_state, &from, to);
}

static bool request_is_read_only(const slashvibe_input_command_request_t *request)
{
    return request->type == INPUT_COMMAND_TASK_LIST || request->type == INPUT_COMMAND_MOTION ||
           strcmp(request->arg, "STATUS") == 0 || strcmp(request->arg, "HELP") == 0;
}

static bool request_context_current(const slashvibe_input_command_request_t *request)
{
    if(request_is_read_only(request)) return true;
    slashvibe_host_display_state_snapshot_t host = {0};
    const bool known = slashvibe_hostlink_get_host_display_state(&host);
    return request->host_session_generation == host.session_generation &&
           request->host_display_known == known && (!known ||
           (host.state != SLASHVIBE_HOST_DISPLAY_ASLEEP &&
            request->host_display_changed_ms == host.changed_ms));
}

bool slashvibe_input_command_runtime_has_pending(void)
{
    const command_slot_state_t state = atomic_load(&s_state);
    return state != SLOT_IDLE && state != SLOT_DONE;
}

static void copy_arg(char *dst, size_t dst_size, const char *src)
{
    if(dst == NULL || dst_size == 0) {
        return;
    }
    if(src == NULL) {
        src = "";
    }
    size_t len = 0;
    while(len < dst_size - 1U && src[len] != '\0') {
        len++;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static const char *skip_spaces(const char *arg)
{
    while(*arg == ' ') ++arg;
    return arg;
}

bool slashvibe_input_command_runtime_is_task_list(const char *arg)
{
    if(arg == NULL) return false;
    const char *token = skip_spaces(arg);
    if(slashvibe_command_token_equals(token, "TASK LIST")) return true;
    if(slashvibe_command_prefixed_value(token, "TASK ") == NULL) return false;

    /* In the old command slot, the entire parameter would be truncated first, and the TASK subparser would then handle any extra spaces. */
    char bounded[INPUT_COMMAND_ARG_MAX];
    copy_arg(bounded, sizeof(bounded), arg);
    const char *value = slashvibe_command_prefixed_value(skip_spaces(bounded), "TASK ");
    return value != NULL && slashvibe_command_token_equals(skip_spaces(value), "LIST");
}

static esp_err_t submit_request(const slashvibe_input_command_request_t *request,
                                char *response,
                                size_t response_size,
                                task_list_reply_t **list_reply)
{
    slashvibe_host_display_state_snapshot_t host = {0};
    const bool known = !request_is_read_only(request) &&
                       slashvibe_hostlink_get_host_display_state(&host);
    if(known && host.state == SLASHVIBE_HOST_DISPLAY_ASLEEP) return ESP_ERR_INVALID_STATE;
    if(!transition(SLOT_IDLE, SLOT_RESERVED)) return ESP_ERR_TIMEOUT;

    s_request = *request;
    s_request.host_display_known = known;
    s_request.host_display_changed_ms = host.changed_ms;
    s_request.host_session_generation = host.session_generation;
    s_response[0] = '\0';
    const TickType_t started = xTaskGetTickCount();
    const TickType_t timeout = pdMS_TO_TICKS(INPUT_COMMAND_WAIT_MS);
    const TickType_t interval = pdMS_TO_TICKS(INPUT_COMMAND_POLL_MS);
    const TickType_t poll = interval > 0 ? interval : 1;
    atomic_store(&s_state, SLOT_QUEUED);

    while(atomic_load(&s_state) != SLOT_DONE) {
        const TickType_t elapsed = xTaskGetTickCount() - started;
        if(elapsed >= timeout) {
            if(transition(SLOT_QUEUED, SLOT_IDLE) ||
               transition(SLOT_RUNNING, SLOT_ABANDONED)) return ESP_ERR_TIMEOUT;
            /* The UI just released the results at the deadline, and they are still being read by the current submitter. */
            break;
        }
        const TickType_t remaining = timeout - elapsed;
        vTaskDelay(remaining < poll ? remaining : poll);
    }

    const esp_err_t result = s_result;
    if(list_reply != NULL) {
        *list_reply = s_list_reply;
        s_list_reply = NULL;
    } else {
        copy_arg(response, response_size, s_response);
    }
    atomic_store(&s_state, SLOT_IDLE);
    return result;
}

esp_err_t slashvibe_input_command_runtime_submit_key(const char *arg,
                                                     const slashvibe_key_command_io_t *io,
                                                     void *user_ctx)
{
    slashvibe_input_command_request_t request = {
        .type = INPUT_COMMAND_KEY,
        .key_io = io != NULL ? *io : (slashvibe_key_command_io_t){0},
        .user_ctx = user_ctx,
    };
    copy_arg(request.arg, sizeof(request.arg), arg);
    return submit_request(&request, NULL, 0U, NULL);
}

static esp_err_t reply_task_list(const slashvibe_input_command_request_t *request,
                                 const slashvibe_ui_command_io_t *io)
{
    if(io == NULL || io->connection_generation == NULL || io->reply_bound == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t generation = io->connection_generation();
    task_list_reply_t *reply = NULL;
    esp_err_t result = submit_request(request, NULL, 0U, &reply);
    if(result == ESP_OK) {
        for(size_t i = 0; i < reply->count; ++i) {
            result = io->reply_bound(reply->lines[i], generation, QUERY_WRITE_TIMEOUT_MS);
            if(result != ESP_OK) break;
        }
    }
    free(reply);
    if(result != ESP_OK) {
        char line[96];
        snprintf(line, sizeof(line), "SVDBG:UI %s", esp_err_to_name(result));
        (void)io->reply_bound(line, generation, QUERY_WRITE_TIMEOUT_MS);
    }
    return result;
}

esp_err_t slashvibe_input_command_runtime_submit_ui(const char *arg,
                                                    const slashvibe_ui_command_io_t *io,
                                                    const slashvibe_ui_command_ops_t *ops,
                                                    void *user_ctx)
{
    slashvibe_input_command_request_t request = {
        .type = INPUT_COMMAND_UI,
        .has_dashboard_ops = ops != NULL && ops->dashboard != NULL,
        .user_ctx = user_ctx,
    };
    copy_arg(request.arg, sizeof(request.arg), arg);
    if(request.has_dashboard_ops) request.dashboard_ops = *ops->dashboard;
    if(slashvibe_input_command_runtime_is_task_list(request.arg)) {
        request.type = INPUT_COMMAND_TASK_LIST;
        return reply_task_list(&request, io);
    }
    request.capture_ui_response = strcmp(request.arg, "STATUS") == 0;
    char response[INPUT_COMMAND_RESPONSE_MAX] = {0};
    esp_err_t ret = submit_request(
        &request,
        request.capture_ui_response ? response : NULL,
        request.capture_ui_response ? sizeof(response) : 0U, NULL);
    if(ret == ESP_OK && io != NULL && io->emit != NULL) {
        if(response[0] != '\0') {
            io->emit(response, user_ctx);
        } else {
            char line[32];
            snprintf(line, sizeof(line), "SVDBG:UI %s", esp_err_to_name(ret));
            io->emit(line, user_ctx);
        }
    }
    return ret;
}

esp_err_t slashvibe_input_command_runtime_submit_motion(const slashvibe_ui_command_io_t *io)
{
    if(io == NULL || io->connection_generation == NULL || io->reply_bound == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint32_t generation = io->connection_generation();
    const slashvibe_input_command_request_t request = {.type = INPUT_COMMAND_MOTION};
    char response[INPUT_COMMAND_RESPONSE_MAX];
    esp_err_t result = submit_request(&request, response, sizeof(response), NULL);
    return result == ESP_OK ? io->reply_bound(response, generation, QUERY_WRITE_TIMEOUT_MS) : result;
}

static esp_err_t capture_motion_status(void)
{
    large_dashboard_motion_inspection_t inspection;
    if(!large_dashboard_get_motion_inspection(&inspection)) {
        return ESP_ERR_INVALID_STATE;
    }
    snprintf(s_response, sizeof(s_response),
             "SVDBG:UI MOTION focus=%u selection_y=%ld transfer=%u "
             "focus_q16=%u page_q16=%u logical=%u animated=%u digest=%llu",
             (unsigned)inspection.focus_index,
             (long)inspection.selection_y,
             inspection.selection_transfer_active ? 1U : 0U,
             (unsigned)inspection.focus_progress_q16,
             (unsigned)inspection.page_progress_q16,
             (unsigned)inspection.logical_controller_count,
             (unsigned)inspection.animated_node_count,
             (unsigned long long)inspection.motion_digest);
    return ESP_OK;
}

static esp_err_t process_key_request(const slashvibe_input_command_request_t *request)
{
    slashvibe_key_command_io_t key_io = request->key_io;
    key_io.lock = NULL;
    key_io.unlock = NULL;
    return slashvibe_key_command_handle(request->arg, &key_io, request->user_ctx);
}

static void capture_ui_response(const char *line, void *user_ctx)
{
    (void)user_ctx;
    copy_arg(s_response, sizeof(s_response), line);
}

static void capture_list_line(const char *line, void *user_ctx)
{
    (void)user_ctx;
    size_t length = strlen(line);
    if(s_list_reply->count >= SLASHVIBE_APP_MAX_TASKS + 2 ||
       length >= sizeof(s_list_reply->lines[0])) {
        s_list_reply->overflow = true;
        return;
    }
    memcpy(s_list_reply->lines[s_list_reply->count++], line, length + 1U);
}

static esp_err_t process_ui_request(const slashvibe_input_command_request_t *request)
{
    slashvibe_ui_command_io_t ui_io = {
        .emit = request->capture_ui_response ? capture_ui_response : NULL,
    };
    const slashvibe_ui_command_ops_t ops = {
        .dashboard = request->has_dashboard_ops ? &request->dashboard_ops : NULL,
    };
    if(request->type == INPUT_COMMAND_TASK_LIST) {
        s_list_reply = calloc(1, sizeof(*s_list_reply));
        if(s_list_reply == NULL) return ESP_ERR_NO_MEM;
        ui_io.emit = capture_list_line;
    }
    esp_err_t result = slashvibe_ui_command_handle_dashboard(
        request->arg, &ui_io, &ops, request->user_ctx);
    if(s_list_reply != NULL && s_list_reply->overflow) return ESP_ERR_INVALID_SIZE;
    return result;
}

bool slashvibe_input_command_runtime_process_pending(void)
{
    if(!transition(SLOT_QUEUED, SLOT_RUNNING)) return false;

    if(!request_context_current(&s_request)) {
        s_result = ESP_ERR_INVALID_STATE;
    } else if(s_request.type == INPUT_COMMAND_MOTION) {
        s_result = capture_motion_status();
    } else if(s_request.type == INPUT_COMMAND_KEY) {
        s_result = process_key_request(&s_request);
    } else {
        s_result = process_ui_request(&s_request);
    }

    if(!transition(SLOT_RUNNING, SLOT_DONE)) {
        /* The submitter timed out. Discard the result and accept the next request. */
        free(s_list_reply);
        s_list_reply = NULL;
        atomic_store(&s_state, SLOT_IDLE);
    }
    return true;
}
