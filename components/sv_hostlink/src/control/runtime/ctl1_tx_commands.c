#include "sdkconfig.h"
#include "ctl1_tx_commands.h"

#if SV_CTL1_TX_CONTROL_ENABLED || SV_CTL1_TX_USB_ENABLED
#include "hostlink/ctl1_worker.h"
#include "usb_cdc_runtime.h"
#if SV_CTL1_TX_CONTROL_ENABLED
#include "ctl1_streaming_session.h"
#include "slashvibe_mic_control_runtime.h"
#endif
#if SV_CTL1_TX_USB_ENABLED
#include "bsp/mic_tx_usb.h"
#endif

#include <stdio.h>
#include <string.h>

static bool tx_command_current(uint32_t generation)
{
    sv_ctl1_ticket_t ticket;
    uint32_t deadline_ms;
    return usb_cdc_runtime_connection_generation() == generation &&
           sv_ctl1_worker_ticket(&ticket, &deadline_ms) && ticket.generation == generation;
}
#endif

#if SV_CTL1_TX_CONTROL_ENABLED
static bool tx_request_current(uint32_t generation)
{
    return tx_command_current(generation) && sv_ctl1_streaming_command_current();
}

static bool byte_field(sv_ctl1_value_t args, const char *name, uint8_t *value)
{
    uint32_t n;
    if (!sv_ctl1_json_uint(sv_ctl1_json_member(args, name), &n) || n > UINT8_MAX) {
        return false;
    }
    *value = (uint8_t)n;
    return true;
}

static bool parse_haptic_custom(sv_ctl1_value_t args, sv_ac710_haptic_custom_t *custom)
{
    return sv_ctl1_json_count(args) == 5 &&
           byte_field(args, "strength", &custom->strength) &&
           byte_field(args, "frequency_hz", &custom->frequency_hz) &&
           byte_field(args, "duration_ms", &custom->duration_ms) &&
           byte_field(args, "count", &custom->count) &&
           byte_field(args, "interval_ms", &custom->interval_ms) &&
           sv_ac710_haptic_custom_valid(custom);
}

static bool parse_enabled(sv_ctl1_value_t args, uint8_t *value)
{
    bool enabled;
    if (!sv_ctl1_json_bool(sv_ctl1_json_member(args, "enabled"), &enabled)) {
        return false;
    }
    *value = enabled;
    return true;
}

static bool parse_tx_argument(uint8_t action, bool mutation, sv_ctl1_value_t args, uint8_t *value)
{
    unsigned count = sv_ctl1_json_count(args);
    if (action == SV_AC710_AUX_GET_CURSOR) {
        return count == 1 && byte_field(args, "channel", value) &&
               (*value == SV_AC710_AUX_LED || *value == SV_AC710_AUX_IMU ||
                *value == SV_AC710_AUX_HAPTIC);
    }
    /* Reads and writes share opcode 0x33. A write without enabled must fail. */
    if (action == SV_AC710_AUX_HAPTIC_ENABLE && !mutation) {
        *value = SV_AC710_AUX_HAPTIC_QUERY;
        return count == 0;
    }
    if (action == SV_AC710_AUX_LED_SET || action == SV_AC710_AUX_HAPTIC_ENABLE) {
        return count == 1 && parse_enabled(args, value);
    }
    if (action == SV_MIC_TX_INACTIVITY_SET) {
        return count == 1 && byte_field(args, "minutes", value);
    }
    if (action == SV_AC710_AUX_HAPTIC_PLAY) {
        return count == 1 && byte_field(args, "effect", value) &&
               sv_ac710_aux_valid(SV_AC710_AUX_HAPTIC, action, *value);
    }
    return count == 0;
}

static const char *device_error(uint8_t error)
{
    switch (error) {
    case 1:
    case SV_AC710_AUX_INVALID: return "invalid_argument";
    case 2: return "apply_failed";
    case 3: return "persist_failed";
    case SV_AC710_AUX_UNSUPPORTED: return "unsupported_method";
    case SV_AC710_AUX_BUSY: return "busy";
    case SV_AC710_AUX_HARDWARE: return "device_failed";
    case SV_AC710_AUX_STALE: return "stale_transaction";
    case SV_AC710_AUX_DISABLED: return "haptic_disabled";
    default: return "invalid_response";
    }
}

static const char *format_tx_reply(uint8_t action, uint8_t arg, const sv_mic_tx_reply_t *reply,
                                   char *out, size_t size)
{
    int n;
    switch (action) {
    case SV_AC710_AUX_GET_CURSOR:
        n = snprintf(out, size, "{\"channel\":%u,\"cursor\":%u}",
                     (unsigned)arg, (unsigned)reply->value);
        break;
    case SV_MIC_TX_BATTERY:
        if (reply->value == UINT8_MAX) {
            n = snprintf(out, size, "{\"valid\":false,\"flags\":%u}", (unsigned)reply->flags);
        } else {
            n = snprintf(out, size, "{\"valid\":true,\"percent\":%u,\"flags\":%u}",
                         (unsigned)reply->value, (unsigned)reply->flags);
        }
        break;
    case SV_MIC_TX_PING:
        n = snprintf(out, size, "{\"token\":%u}", (unsigned)reply->transaction);
        break;
    case SV_MIC_TX_VOLTAGE:
        if (reply->value == UINT16_MAX) {
            n = snprintf(out, size, "{\"valid\":false}");
        } else {
            n = snprintf(out, size, "{\"valid\":true,\"voltage_mv\":%u}", (unsigned)reply->value);
        }
        break;
    case SV_MIC_TX_INACTIVITY_GET:
    case SV_MIC_TX_INACTIVITY_SET:
        n = snprintf(out, size, "{\"minutes\":%u}", (unsigned)reply->value);
        break;
    case SV_AC710_AUX_LED_GET:
    case SV_AC710_AUX_LED_SET:
    case SV_AC710_AUX_HAPTIC_ENABLE:
        n = snprintf(out, size, "{\"enabled\":%s}", reply->value == 0x11 ? "true" : "false");
        break;
    default:
        /* Preserve the peer's distinct accepted, running and final results. */
        n = snprintf(out, size, "{\"result\":%u}", (unsigned)reply->value);
        break;
    }
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

static const char *execute_tx_command(uint8_t action, bool mutation, sv_ctl1_value_t args,
                                      char *out, size_t size)
{
    uint8_t arg = 0;
    sv_ac710_haptic_custom_t custom;
    const bool custom_play = action == SV_AC710_AUX_HAPTIC_PLAY_CUSTOM;
    const bool valid = custom_play ? parse_haptic_custom(args, &custom)
                                   : parse_tx_argument(action, mutation, args, &arg);
    if (!valid) {
        return "invalid_argument";
    }
    sv_ctl1_ticket_t ticket;
    uint32_t deadline;
    if (!sv_ctl1_worker_ticket(&ticket, &deadline)) {
        return "unavailable";
    }
    const slashvibe_mic_exchange_context_t exchange = {
        .deadline_ms = deadline,
        .connection_generation = ticket.generation,
        .is_current = tx_request_current,
    };
    const char *error = sv_ctl1_streaming_prepare_command(action, &exchange);
    if (error) {
        return error;
    }
    bool issued = false;
    sv_mic_tx_reply_t reply;
    esp_err_t result = custom_play
        ? sv_mic_tx_play_custom(&custom, &exchange, &reply, &issued)
        : sv_mic_tx_exchange(action, arg, &exchange, &reply, &issued);
    if (result != ESP_OK) {
        if (mutation && issued) {
            if (action == SV_AC710_AUX_IMU_OPEN_STREAM) {
                sv_ctl1_streaming_open_unknown();
            }
            return "outcome_unknown";
        }
        if (result == ESP_ERR_TIMEOUT) {
            return "timeout";
        }
        return result == ESP_ERR_INVALID_STATE ? "busy" : "unavailable";
    }
    if (reply.error) {
        return device_error(reply.error);
    }
    sv_ctl1_streaming_finish_command(action, arg, reply.value);
    return format_tx_reply(action, arg, &reply, out, size);
}

/* Methods sharing an opcode (e.g. 0x33) can have different semantics. Declare
 * access and IMU delivery permissions per method. MicControl owns radio retries. */
typedef enum { TX_READ, TX_WRITE } tx_access_t;
typedef enum { IMU_PAUSE, IMU_ALLOW } imu_policy_t;

#define TX_COMMANDS(X) \
    X(tx_cursor_read, SV_AC710_AUX_GET_CURSOR, TX_READ, IMU_ALLOW) \
    X(tx_ping, SV_MIC_TX_PING, TX_READ, IMU_ALLOW) \
    X(haptic_play_custom, SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, TX_WRITE, IMU_ALLOW) \
    X(haptic_play, SV_AC710_AUX_HAPTIC_PLAY, TX_WRITE, IMU_ALLOW) \
    X(haptic_state_read, SV_AC710_AUX_HAPTIC_GET_STATE, TX_READ, IMU_ALLOW) \
    X(haptic_stop, SV_AC710_AUX_HAPTIC_STOP, TX_WRITE, IMU_ALLOW) \
    X(imu_calibration_cancel, SV_AC710_AUX_IMU_CANCEL_CALIBRATION, TX_WRITE, IMU_PAUSE) \
    X(imu_calibration_read, SV_AC710_AUX_IMU_GET_CALIBRATION, TX_READ, IMU_PAUSE) \
    X(imu_calibration_restart, SV_AC710_AUX_IMU_RECALIBRATE, TX_WRITE, IMU_PAUSE) \
    X(imu_calibration_start, SV_AC710_AUX_IMU_START_CALIBRATION, TX_WRITE, IMU_PAUSE) \
    X(imu_stream_close, SV_AC710_AUX_IMU_CLOSE_STREAM, TX_WRITE, IMU_PAUSE) \
    X(imu_stream_open, SV_AC710_AUX_IMU_OPEN_STREAM, TX_WRITE, IMU_PAUSE) \
    X(imu_stream_read, SV_AC710_AUX_IMU_GET_STREAM, TX_READ, IMU_PAUSE) \
    X(haptic_enabled_read, SV_AC710_AUX_HAPTIC_ENABLE, TX_READ, IMU_ALLOW) \
    X(haptic_enabled_set, SV_AC710_AUX_HAPTIC_ENABLE, TX_WRITE, IMU_PAUSE) \
    X(tx_inactivity_read, SV_MIC_TX_INACTIVITY_GET, TX_READ, IMU_ALLOW) \
    X(tx_inactivity_set, SV_MIC_TX_INACTIVITY_SET, TX_WRITE, IMU_PAUSE) \
    X(tx_led_read, SV_AC710_AUX_LED_GET, TX_READ, IMU_ALLOW) \
    X(tx_led_set, SV_AC710_AUX_LED_SET, TX_WRITE, IMU_PAUSE) \
    X(tx_battery_refresh, SV_MIC_TX_BATTERY, TX_READ, IMU_ALLOW) \
    X(tx_voltage_read, SV_MIC_TX_VOLTAGE, TX_READ, IMU_ALLOW)

#define TX_HANDLER(name, action, access, imu) \
    const char *sv_ctl1_##name(const sv_ctl1_device_t *device, sv_ctl1_value_t args, \
                               char *out, size_t size) \
    { \
        (void)device; \
        return execute_tx_command(action, access == TX_WRITE, args, out, size); \
    }
TX_COMMANDS(TX_HANDLER)
#undef TX_HANDLER

typedef struct {
    sv_ctl1_method_fn handle;
    tx_access_t access;
    imu_policy_t imu;
} tx_policy_t;

#define TX_POLICY(name, action, access, imu) {sv_ctl1_##name, access, imu},
static const tx_policy_t s_tx_policies[] = {
    TX_COMMANDS(TX_POLICY)
};
#undef TX_POLICY
#undef TX_COMMANDS

static const tx_policy_t *tx_policy(sv_ctl1_method_fn handle)
{
    for (size_t i = 0; i < sizeof(s_tx_policies) / sizeof(s_tx_policies[0]); ++i) {
        if (s_tx_policies[i].handle == handle) {
            return &s_tx_policies[i];
        }
    }
    return NULL;
}

bool sv_ctl1_tx_is_query(sv_ctl1_method_fn handle)
{
    const tx_policy_t *policy = tx_policy(handle);
    return policy && policy->access == TX_READ;
}

bool sv_ctl1_tx_allows_imu_events(sv_ctl1_method_fn handle)
{
    const tx_policy_t *policy = tx_policy(handle);
    return policy && policy->imu == IMU_ALLOW;
}
#endif

#if SV_CTL1_TX_USB_ENABLED
/* The CTL1 string limit applies to the whole hex string, including any framing bytes. */
enum { USB_WIRE_REQUEST_MAX = SV_CTL1_JSON_STRING_MAX / 2 };
_Static_assert(SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD * 2 <= SV_CTL1_JSON_STRING_MAX,
               "CH1 payload must fit a CTL1 hex string");

bool sv_ctl1_tx_usb_timeout(sv_ctl1_value_t args, uint32_t *timeout_ms)
{
    const sv_ctl1_value_t field = sv_ctl1_json_member(args, "timeout_ms");
    if (!field.size) {
        return true;
    }
    uint32_t value;
    if (!sv_ctl1_json_uint(field, &value) ||
        value < BSP_MIC_TX_USB_CONTROL_MIN_TIMEOUT_MS ||
        value > BSP_MIC_TX_USB_CONTROL_MAX_TIMEOUT_MS) {
        return false;
    }
    *timeout_ms = value;
    return true;
}

const char *sv_ctl1_tx_usb_capabilities(const sv_ctl1_device_t *device, sv_ctl1_value_t args,
                                        char *out, size_t size)
{
    (void)device;
    if (sv_ctl1_json_count(args)) {
        return "invalid_argument";
    }
    /* Report P4 bridge capabilities. The host checks TX command support separately. */
    int n = snprintf(out, size,
        "{\"version\":2,\"channel\":%u,\"max_request_bytes\":%u,\"max_reply_bytes\":%u,"
        "\"max_wire_request_bytes\":%u,\"max_wire_reply_bytes\":%u,"
        "\"min_timeout_ms\":%u,\"default_timeout_ms\":%u,\"max_timeout_ms\":%u,"
        "\"variable_length\":true,\"connected\":%s}",
        SLASHVIBE_AW_UART_CHANNEL_CONTROL, SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD,
        SLASHVIBE_AW_UART_CONTROL_MAX_PAYLOAD, (unsigned)USB_WIRE_REQUEST_MAX,
        SLASHVIBE_AW_UART_CONTROL_MAX_WIRE, (unsigned)BSP_MIC_TX_USB_CONTROL_MIN_TIMEOUT_MS,
        (unsigned)BSP_MIC_TX_USB_CONTROL_TIMEOUT_MS, (unsigned)BSP_MIC_TX_USB_CONTROL_MAX_TIMEOUT_MS,
        bsp_mic_tx_usb_control_connected() ? "true" : "false");
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static size_t parse_hex(sv_ctl1_value_t hex, uint8_t *bytes, size_t capacity)
{
    if (hex.size < 4 || hex.size % 2 || hex.text[0] != '"' || hex.text[hex.size - 1] != '"') {
        return 0;
    }
    const size_t length = (hex.size - 2) / 2;
    if (length > capacity) {
        return 0;
    }
    for (size_t i = 0; i < length; ++i) {
        int hi = hex_digit(hex.text[2 * i + 1]);
        int lo = hex_digit(hex.text[2 * i + 2]);
        if (hi < 0 || lo < 0) {
            return 0;
        }
        bytes[i] = (uint8_t)((hi << 4) | lo);
    }
    return length;
}

static void copy_control_frame(const slashvibe_aw_uart_frame_t *frame, void *context)
{
    slashvibe_tx_usb_control_frame_t *request = context;
    if (frame->channel == SLASHVIBE_AW_UART_CHANNEL_CONTROL &&
        frame->payload_length <= sizeof(request->payload)) {
        request->sequence = frame->sequence;
        request->payload_length = frame->payload_length;
        memcpy(request->payload, frame->payload, frame->payload_length);
    }
}

static bool parse_usb_control(sv_ctl1_value_t args, slashvibe_tx_usb_control_frame_t *request)
{
    const bool has_timeout = sv_ctl1_json_member(args, "timeout_ms").size != 0;
    if (sv_ctl1_json_count(args) != (has_timeout ? 2u : 1u)) {
        return false;
    }
    const sv_ctl1_value_t hex = sv_ctl1_json_member(args, "hex");
    if (hex.size) {
        request->payload_length = (uint16_t)parse_hex(hex, request->payload, sizeof(request->payload));
        return slashvibe_tx_usb_control_valid(request);
    }
    /* Require one complete frame with a single trailing delimiter, even if the parser can resync. */
    uint8_t wire[USB_WIRE_REQUEST_MAX];
    size_t length = parse_hex(sv_ctl1_json_member(args, "wire_hex"), wire, sizeof(wire));
    if (!length || wire[length - 1] || memchr(wire, 0, length - 1)) {
        return false;
    }
    slashvibe_aw_uart_parser_t parser;
    slashvibe_aw_uart_parser_init_ac710_usb(&parser);
    slashvibe_aw_uart_parser_feed(&parser, wire, length, copy_control_frame, request);
    return request->sequence && slashvibe_tx_usb_control_valid(request);
}

static const char *format_usb_control(const slashvibe_tx_usb_control_frame_t *reply,
                                      bool framed, char *out, size_t size)
{
    const uint8_t *bytes = reply->payload;
    size_t length = reply->payload_length;
    if (!reply->sequence || !length || length > sizeof(reply->payload)) {
        return "invalid_response";
    }
    uint8_t wire[SLASHVIBE_AW_UART_CONTROL_MAX_WIRE];
    if (framed) {
        if (!slashvibe_aw_uart_control_frame_encode(reply->sequence, reply->payload,
                reply->payload_length, wire, sizeof(wire), &length)) {
            return "invalid_response";
        }
        bytes = wire;
    }
    static const char digits[] = "0123456789abcdef";
    char hex[2 * sizeof(wire) + 1];
    for (size_t i = 0; i < length; ++i) {
        hex[2 * i] = digits[bytes[i] >> 4];
        hex[2 * i + 1] = digits[bytes[i] & 15u];
    }
    hex[2 * length] = '\0';
    int n = snprintf(out, size, "{\"%s\":\"%s\"}", framed ? "wire_hex" : "hex", hex);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

const char *sv_ctl1_tx_usb_exchange(const sv_ctl1_device_t *device, sv_ctl1_value_t args,
                                    char *out, size_t size)
{
    (void)device;
    slashvibe_tx_usb_control_frame_t request = {0}, reply;
    if (!parse_usb_control(args, &request)) {
        return "invalid_argument";
    }
    sv_ctl1_ticket_t ticket;
    uint32_t deadline_ms;
    if (!sv_ctl1_worker_ticket(&ticket, &deadline_ms)) {
        return "unavailable";
    }
    bool issued = false;
    esp_err_t result = slashvibe_tx_usb_runtime_init();
    if (result == ESP_OK) {
        result = bsp_mic_tx_usb_control_exchange(&request, deadline_ms, ticket.generation,
                                                 tx_command_current, &reply, &issued);
    }
    if (result == ESP_OK) {
        return format_usb_control(&reply, request.sequence != 0, out, size);
    }
    /* Only PING is known to be read-only. Once submitted, other commands must not
     * prompt the host to retry automatically. */
    if (issued && request.payload[0] != SLASHVIBE_TX_USB_PING_REQUEST) {
        return "outcome_unknown";
    }
    switch (result) {
    case ESP_ERR_TIMEOUT: return "timeout";
    case ESP_ERR_NOT_FINISHED: return "busy";
    case ESP_ERR_INVALID_ARG: return "invalid_argument";
    default: return "unavailable";
    }
}
#endif
