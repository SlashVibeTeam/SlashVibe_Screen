/* Exercise the production CDC entry point, method table, JSON parser, session
 * cache, single worker and event sender offline. */
#include "ctl1_dock.h"
#include "ctl1_tx_commands.h"
#include "ctl1_imu_events.h"
#include "ctl1_streaming_session.h"
#include "hostlink/ctl1_cdc.h"
#include "hostlink/ctl1_mic.h"
#include "hostlink/ctl1_queries.h"
#include "hostlink/ctl1_worker.h"
#include "hostlink/usb_frame_tx.h"
#include "bsp/board_led.h"
#include "bsp/mic_tx_usb.h"
#include "bsp/pogo_power.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_action_input_port.h"
#include "slashvibe_boot_health.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_mic_control_runtime.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "sv_mic/sv_mic_hall.h"
#include "sv_ota_inspect.h"
#include "sv_settings.h"
#include "sv_hostlink_maintenance.h"
#include "usb_ota_session_runtime.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define TEST_USB_CONTROL_ENABLED \
    (CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE && CONFIG_SLASHVIBE_TX_USB_AC710_COMPAT && \
     CONFIG_SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED)

static uint32_t s_now, s_generation, s_mode;
static unsigned s_sent, s_attempts;
static char s_last[SV_CTL1_JSON_MAX + 1];
static esp_err_t s_writer;
static sv_mic_tx_battery_t s_battery;
static bool s_legacy_busy, s_pairing, s_updating;
static bool s_tx_owned, s_tx_recent, s_dock_ota_active;
#if SV_CTL1_TX_CONTROL_ENABLED || TEST_USB_CONTROL_ENABLED
static esp_err_t s_transport;
static bool s_issued, s_disconnect;
#endif
#if SV_CTL1_TX_CONTROL_ENABLED
static unsigned s_calls, s_reads;
static esp_err_t s_sample_status;
static uint8_t s_action, s_arg;
static sv_ac710_haptic_custom_t s_custom;
static sv_mic_tx_reply_t s_result;
static sv_mic_imu_snapshot_t s_sample;
static bool s_expire, s_late;
static uint32_t s_source = 1;
static bool s_simulate, s_drop_open_ack;
static uint8_t s_imu_state, s_motor_state, s_calibration;
static unsigned s_op_count[256];
static bool s_timeline;
static void timeline_tick(void);
static void timeline_frame(void);
uint32_t sv_mic_tx_source_generation(void) { return s_source; }
#endif
static uint32_t display_session(void) { return s_mode; }

int64_t esp_timer_get_time(void) { return (int64_t)s_now * 1000; }
static uint32_t s_wait_ms;
void usb_cdc_runtime_limit_poll_wait(uint32_t delay_ms)
{
    if (delay_ms < s_wait_ms) {
        s_wait_ms = delay_ms;
    }
}
uint32_t usb_cdc_runtime_connection_generation(void) { return s_generation; }
bool usb_ota_session_runtime_is_active(void) { return s_updating; }
bool slashvibe_rx_uart_ota_bridge_is_active(void) { return false; }
bool slashvibe_tx_usb_ota_bridge_is_active(void) { return s_tx_owned; }
bool slashvibe_tx_usb_ota_bridge_has_recent_activity(void) { return s_tx_recent; }
/* tests/host/controller_dock covers dock events. Pause them here to keep frame counts exact. */
bool sv_ctl1_update_tx_dock_pause(sv_ctl1_dock_events_t *events, bool ota_active, uint32_t now_ms)
{
    (void)events;
    s_dock_ota_active = ota_active;
    (void)now_ms;
    return true;
}
void sv_ctl1_poll_tx_dock(sv_ctl1_dock_events_t *events, sv_ctl1_stream_t *stream,
                          const slashvibe_tx_usb_dock_t *dock)
{
    (void)events;
    (void)stream;
    (void)dock;
    assert(false);
}
const char *sv_ctl1_tx_dock(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out,
                            size_t size)
{
    (void)device;
    (void)args;
    (void)out;
    (void)size;
    return "unavailable";
}
void slashvibe_tx_usb_runtime_get_dock(slashvibe_tx_usb_dock_t *out) { (void)out; assert(false); }
static bool controller_command_active(void)
{
    return s_legacy_busy || sv_ctl1_tx_command_active();
}
const sv_hostlink_maintenance_platform_t *sv_hostlink_maintenance_platform(void)
{
    static const sv_hostlink_maintenance_platform_t platform = {
        .controller_command_active = controller_command_active,
    };
    return &platform;
}

void slashvibe_ac710_pair_runtime_get_status(slashvibe_ac710_pair_runtime_status_t *out)
{
    *out = (slashvibe_ac710_pair_runtime_status_t){.active = s_pairing};
}

esp_err_t sv_usb_frame_write_bound(uint8_t address, const void *body, size_t size,
                                   uint32_t generation, uint32_t timeout_ms,
                                   uint32_t (*current)(void))
{
    assert(address == SV_USB_CONTROL_MESSAGE && timeout_ms == 0);
    assert(generation == s_generation && generation == current());
    assert(size && size < sizeof(s_last) && !memchr(body, 0, size));
    ++s_attempts;
    if (s_writer == ESP_OK) {
        memcpy(s_last, body, size);
        s_last[size] = 0;
        ++s_sent;
#if SV_CTL1_TX_CONTROL_ENABLED
        if (s_timeline) {
            timeline_frame();
        }
#endif
    }
    return s_writer;
}

#if TEST_USB_CONTROL_ENABLED
static unsigned s_usb_init_calls, s_usb_calls;
static esp_err_t s_usb_init_status;
static slashvibe_tx_usb_control_frame_t s_usb_request, s_usb_reply;
static uint32_t s_usb_timeout_ms = 1000;
static bool s_usb_connected;

bool bsp_mic_tx_usb_control_connected(void)
{
    return s_usb_connected;
}

esp_err_t slashvibe_tx_usb_runtime_init(void)
{
    assert(sv_ctl1_tx_command_active());
    ++s_usb_init_calls;
    return s_usb_init_status;
}

esp_err_t bsp_mic_tx_usb_control_exchange(const slashvibe_tx_usb_control_frame_t *request,
    uint32_t deadline_ms, uint32_t generation, bool (*is_current)(uint32_t),
    slashvibe_tx_usb_control_frame_t *reply, bool *issued)
{
    sv_ctl1_ticket_t ticket;
    uint32_t deadline;
    assert(sv_ctl1_worker_ticket(&ticket, &deadline));
    assert(deadline == deadline_ms && deadline_ms == ticket.started_ms + s_usb_timeout_ms);
    assert(s_now - ticket.started_ms < s_usb_timeout_ms);
    assert(request->payload_length >= 1 && request->payload_length <= 32);
    assert(generation == s_generation && is_current(generation) && !is_current(generation + 1));
    ++s_usb_calls;
    s_usb_request = *request;
    *issued = s_issued;
    if (s_disconnect) {
        ++s_generation;
        assert(!is_current(generation) && !is_current(s_generation));
        usb_ctl1_reset();
        return ESP_ERR_INVALID_STATE;
    }
    if (s_transport == ESP_OK) {
        *reply = s_usb_reply;
    }
    return s_transport;
}
#endif

#if SV_CTL1_TX_CONTROL_ENABLED
static esp_err_t record_exchange(uint8_t action, uint8_t arg,
                                 const slashvibe_mic_exchange_context_t *exchange,
                                 sv_mic_tx_reply_t *reply, bool *issued)
{
    assert(sv_ctl1_tx_command_active());
    assert(exchange->connection_generation == s_generation && exchange->is_current(s_generation));
    assert(!exchange->is_current(s_generation + 1));
    sv_ctl1_ticket_t ticket;
    uint32_t deadline;
    if (sv_ctl1_worker_ticket(&ticket, &deadline)) {
        assert(exchange->deadline_ms == ticket.started_ms + SV_CTL1_TX_BUDGET_MS);
        assert(exchange->deadline_ms == deadline && s_now - ticket.started_ms < SV_CTL1_TX_BUDGET_MS);
    } else {
        assert(s_simulate && sv_ctl1_streaming_cleanup_pending());
    }
    ++s_calls;
    s_action = action;
    s_arg = arg;
    *issued = s_issued;
    *reply = s_result;
    if (s_simulate) {
        ++s_op_count[action];
        *reply = (sv_mic_tx_reply_t){0};
        switch (action) {
        case 0x20: reply->value = s_imu_state; break;
        case SV_AC710_AUX_IMU_OPEN_STREAM:
            if (s_imu_state != 18) {
                reply->value = 1;
                s_imu_state = 17;
            }
            if (s_drop_open_ack) {
                *issued = true;
                return ESP_ERR_TIMEOUT;
            }
            s_sample.streaming = true;
            s_sample.stream_generation = s_generation;
            break;
        case SV_AC710_AUX_IMU_CLOSE_STREAM:
            assert(s_calibration >= 100);
            s_imu_state = 16;
            s_sample.streaming = false;
            s_sample.stamp.freshness = SV_MIC_NO_SAMPLE;
            break;
        case 0x26: reply->value = s_calibration; break;
        case 0x30: reply->value = s_motor_state; break;
        case 0x31: reply->value = 1; s_motor_state = 18; break;
        case 0x32: s_motor_state = 16; break;
        default: assert(false);
        }
    }
    if (s_timeline) {
        assert(action == SV_AC710_AUX_HAPTIC_PLAY || action == SV_AC710_AUX_HAPTIC_GET_STATE);
        /* Advance the CDC reader while the worker waits for the radio transaction in RUNNING. */
        for (unsigned i = 0; i < 6; ++i) {
            timeline_tick();
        }
    }
    if (s_disconnect) {
        ++s_generation;
        usb_ctl1_reset();
        assert(!exchange->is_current(exchange->connection_generation));
    } else if (s_late) {
        s_now = exchange->deadline_ms;
    } else if (s_expire) {
        s_now = exchange->deadline_ms;
        assert(!usb_ctl1_poll());
        assert(!exchange->is_current(s_generation));
    }
    return s_transport;
}

esp_err_t sv_mic_tx_exchange(uint8_t action, uint8_t arg,
                             const slashvibe_mic_exchange_context_t *exchange,
                             sv_mic_tx_reply_t *reply, bool *issued)
{
    assert(action != SV_AC710_AUX_HAPTIC_PLAY_CUSTOM);
    return record_exchange(action, arg, exchange, reply, issued);
}

esp_err_t sv_mic_tx_play_custom(const sv_ac710_haptic_custom_t *custom,
                                const slashvibe_mic_exchange_context_t *exchange,
                                sv_mic_tx_reply_t *reply, bool *issued)
{
    assert(sv_ac710_haptic_custom_valid(custom));
    s_custom = *custom;
    return record_exchange(SV_AC710_AUX_HAPTIC_PLAY_CUSTOM, 0, exchange, reply, issued);
}

esp_err_t sv_mic_imu_read(sv_mic_imu_snapshot_t *out)
{
    ++s_reads;
    *out = s_sample;
    out->source = s_source;
    return s_sample_status;
}
#endif

/* Hardware status, device settings and OTA stubs satisfy the linker without generating events. */
esp_err_t sv_mic_tx_battery_read(sv_mic_tx_battery_t *out)
{
    *out = s_battery;
    return ESP_OK;
}
esp_err_t sv_mic_tx_hall_read(sv_mic_tx_hall_t *out) { (void)out; return ESP_FAIL; }
esp_err_t sv_mic_rx_uart_stats(sv_mic_rx_uart_stats_t *out) { (void)out; return ESP_FAIL; }
static sv_mic_capture_stats_t s_capture;
esp_err_t sv_mic_capture_stats(sv_mic_capture_stats_t *out)
{
    *out = s_capture;
    return ESP_OK;
}
esp_err_t sv_ota_inspect(sv_ota_inspection_t *out) { (void)out; return ESP_FAIL; }
esp_err_t board_led_get_status(board_led_status_t *out) { (void)out; return ESP_FAIL; }
void board_pogo_power_get_status(board_pogo_power_status_t *out) { (void)out; assert(false); }
void sv_boot_health_get_status(sv_boot_health_status_t *out) { (void)out; assert(false); }
void slashvibe_action_input_port_snapshot(slashvibe_action_input_port_snapshot_t *out)
{
    (void)out;
    assert(false);
}
void slashvibe_hostlink_get_runtime_stats(slashvibe_hostlink_runtime_stats_t *out)
{
    (void)out;
    assert(false);
}
const char *sv_settings_persistence_name(sv_settings_persistence_t state)
{
    (void)state;
    return "unknown";
}
esp_err_t sv_settings_read_view(sv_settings_view_t *out, uint32_t timeout_ms)
{
    (void)out;
    (void)timeout_ms;
    return ESP_FAIL;
}
sv_settings_sync_status_t sv_settings_apply_deferred(uint32_t revision, uint32_t mask,
                                                      const sv_settings_t *patch,
                                                      sv_settings_view_t *out)
{
    (void)revision;
    (void)mask;
    (void)patch;
    (void)out;
    assert(false);
    return SV_SETTINGS_SYNC_BUSY;
}

static bool no(void) { return false; }
static bool yes(void) { return true; }
static const char *reset_name(void) { return "host"; }

static void feed(const char *json)
{
    usb_ctl1_receive((const uint8_t *)json, strlen(json));
}

static void request(unsigned id, const char *method, const char *args)
{
    char json[256];
    int n = snprintf(json, sizeof(json),
        "{\"id\":%u,\"target\":\"TX\",\"method\":\"%s\",\"args\":%s}", id, method, args);
    assert(n > 0 && (size_t)n < sizeof(json));
    feed(json);
}

static void hello(void)
{
    unsigned before = s_sent;
    feed("{\"id\":1,\"target\":\"ESP32P4\",\"method\":\"sys.protocol.hello\",\"args\":{}}");
    assert(s_sent == before + 1 && strstr(s_last, "\"board\":\"" TEST_BOARD "\""));
}

static void fresh_binding(void)
{
    ++s_generation;
    usb_ctl1_reset();
    hello();
}

static void expect(const char *json)
{
    if (strcmp(json, s_last)) {
        fprintf(stderr, "expected %s\nreceived %s\n", json, s_last);
        assert(false);
    }
}

static void expect_tx(unsigned id, const char *method, const char *body)
{
    char json[SV_CTL1_JSON_MAX + 1];
    bool error = body[0] != '{';
    bool retry = !strcmp(body, "timeout") || !strcmp(body, "busy") || !strcmp(body, "unavailable");
    char code[128];
    if (error) {
        snprintf(code, sizeof(code), "{\"code\":\"%s\",\"retryable\":%s}", body,
                 retry ? "true" : "false");
    }
    snprintf(json, sizeof(json), "{\"id\":%u,\"target\":\"TX\",\"method\":\"%s\",\"%s\":%s}",
             id, method, error ? "error" : "ok", error ? code : body);
    expect(json);
}

static void exchange(unsigned id, const char *method, const char *args, const char *body)
{
    unsigned before = s_sent;
    request(id, method, args);
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    expect_tx(id, method, body);
}

static void test_usb_capabilities(void)
{
    fresh_binding();
    const char *method = "usb.control.capabilities";
#if TEST_USB_CONTROL_ENABLED
    /* Read bridge limits and connection state without starting USB, queueing work or sending data. */
    for (unsigned i = 0; i < 2; ++i) {
        s_usb_connected = i != 0;
        unsigned before = s_sent;
        request(i + 2, method, "{}");
        assert(s_sent == before + 1 && !sv_ctl1_tx_command_active());
        char body[320];
        snprintf(body, sizeof(body),
                 "{\"version\":2,\"channel\":1,\"max_request_bytes\":32,\"max_reply_bytes\":32,"
                 "\"max_wire_request_bytes\":32,\"max_wire_reply_bytes\":44,\"min_timeout_ms\":100,"
                 "\"default_timeout_ms\":1000,\"max_timeout_ms\":3000,\"variable_length\":true,"
                 "\"connected\":%s}", i ? "true" : "false");
        expect_tx(i + 2, method, body);
    }
    request(4, method, "{\"channel\":1}");
    expect_tx(4, method, "invalid_argument");
    assert(!s_usb_init_calls && !s_usb_calls);
#else
    exchange(2, method, "{}", "unsupported_method");
#endif
}

static void test_usb_control(void)
{
    fresh_binding();
    const char *method = "usb.control.exchange";
    const char *ping = "{\"hex\":\"1e2Aa55A\"}";
#if TEST_USB_CONTROL_ENABLED
    const char *invalid[] = {
        "{}", "{\"hex\":1234567890}", "{\"hex\":\"1e2aa55\"}", "{\"hex\":\"1e2aa55a0\"}",
        "{\"hex\":\"1e2Ga55a\"}", "{\"hex\":\" 12aa55a\"}", "{\"hex\":\"1e2aa55a\",\"channel\":1}",
        "{\"hex\":\"1e2aa500\"}", "{\"hex\":\"1e2a005a\"}", "{\"hex\":\"1f2aa55a\"}",
        "{\"hex\":\"\"}", "{\"hex\":\"1e\"}", "{\"hex\":\"1e2aa55a00\"}", "{\"hex\":\"1F\"}",
        "{\"hex\":\"ab\",\"timeout_ms\":99}", "{\"hex\":\"ab\",\"timeout_ms\":3001}",
        "{\"hex\":\"ab\",\"timeout_ms\":4294967296}", "{\"hex\":\"ab\",\"timeout_ms\":true}",
        "{\"hex\":\"ab\",\"timeout_ms\":\"100\"}", "{\"timeout_ms\":500}",
        "{\"hex\":\"ab\",\"timeout_ms\":500,\"extra\":0}",
    };
    unsigned id = 2;
    s_pairing = true;
    exchange(id++, method, ping, "busy");
    s_pairing = false;
    s_updating = true;
    exchange(id++, method, ping, "busy");
    s_updating = false;
    s_legacy_busy = true;
    exchange(id++, method, ping, "busy");
    s_legacy_busy = false;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        exchange(id++, method, invalid[i], "invalid_argument");
    }
    request(id, method,
            "{\"hex\":\"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20\"}");
    expect("{\"id\":0,\"target\":\"ESP32P4\",\"method\":\"sys.frame.reject\","
           "\"error\":{\"code\":\"bad_frame\",\"retryable\":false}}");
    assert(!s_usb_init_calls && !s_usb_calls);
    s_usb_reply.sequence = 3;
    s_usb_reply.payload_length = 4;
    memcpy(s_usb_reply.payload, "\x1f\x2a\xa5\x5a", 4);
    exchange(id, method, ping, "{\"hex\":\"1f2aa55a\"}");
    assert(s_usb_request.sequence == 0 && s_usb_request.payload_length == 4);
    assert(memcmp(s_usb_request.payload, "\x1e\x2a\xa5\x5a", 4) == 0);
    exchange(id, method, ping, "{\"hex\":\"1f2aa55a\"}");
    const char *command = "{\"hex\":\"ab00ff12\"}";
    exchange(id++, method, command, "id_reused");
    assert(s_usb_init_calls == 1 && s_usb_calls == 1);

    memcpy(s_usb_reply.payload, "\x00\xfe\x22\x03", 4);
    exchange(id++, method, command, "{\"hex\":\"00fe2203\"}");
    assert(s_usb_request.sequence == 0);
    assert(memcmp(s_usb_request.payload, "\xab\x00\xff\x12", 4) == 0);
    s_usb_init_status = ESP_FAIL;
    exchange(id++, method, command, "unavailable");
    assert(s_usb_init_calls == 3 && s_usb_calls == 2);
    s_usb_init_status = ESP_OK;
    s_transport = ESP_ERR_NOT_FINISHED;
    exchange(id++, method, command, "busy");
    s_transport = ESP_ERR_INVALID_ARG;
    exchange(id++, method, command, "invalid_argument");
    s_transport = ESP_ERR_TIMEOUT;
    exchange(id++, method, command, "timeout");
    s_issued = true;
    exchange(id++, method, ping, "timeout");
    exchange(id, method, command, "outcome_unknown");
    unsigned calls = s_usb_calls;
    exchange(id++, method, command, "outcome_unknown");
    assert(s_usb_calls == calls);
    s_issued = false;
    s_transport = ESP_OK;

    request(id, method, command);
    s_now += 1000;
    assert(!usb_ctl1_poll());
    expect_tx(id++, method, "timeout");
    sv_ctl1_worker_run_one();
    assert(s_usb_calls == calls);
    s_disconnect = true;
    unsigned sent = s_sent;
    request(id, method, command);
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == sent && s_usb_calls == calls + 1);
    s_disconnect = false;
    puts("PASS TX USB control payloads, replay, deadline, errors and generation");
#else
    exchange(2, method, ping, "unsupported_method");
    puts("PASS unavailable TX USB control omitted");
#endif
}

#if TEST_USB_CONTROL_ENABLED
static void test_usb_variable_payloads(void)
{
    /* TX 1.1.0.131 opcode 0x18 reply formats with synthetic values and device IDs. */
    static const struct {
        uint8_t group;
        const char *reply;
    } groups[] = {
        {1, "190141433731305458008300010107"},
        {2, "190254106307"},
        {3, "190378563412010203040501"},
        {4, "19040191040010000f"},
        {5, "1905000102030405060708090a0b0c0d0e0f"},
        {0xfe, "19fe"},
    };
    fresh_binding();
    const char *method = "usb.control.exchange";
    unsigned id = 2;
    for (size_t i = 0; i < sizeof(groups) / sizeof(groups[0]); ++i) {
        char args[32], body[64];
        snprintf(args, sizeof(args), "{\"hex\":\"18%02X0000\"}", (unsigned)groups[i].group);
        snprintf(body, sizeof(body), "{\"hex\":\"%s\"}", groups[i].reply);
        s_usb_reply.sequence = (uint16_t)id;
        s_usb_reply.payload_length = (uint16_t)(strlen(groups[i].reply) / 2);
        for (size_t j = 0; j < s_usb_reply.payload_length; ++j) {
            assert(sscanf(groups[i].reply + 2 * j, "%2hhx", &s_usb_reply.payload[j]) == 1);
        }
        exchange(id++, method, args, body);
        const uint8_t expected[] = {0x18, groups[i].group, 0, 0};
        assert(!s_usb_request.sequence && s_usb_request.payload_length == sizeof(expected));
        assert(!memcmp(s_usb_request.payload, expected, sizeof(expected)));
    }

    /* Opaque payloads cover both size limits, unequal lengths and embedded zeros. */
    s_usb_reply.payload_length = 1;
    s_usb_reply.payload[0] = 0;
    exchange(id++, method, "{\"hex\":\"aB\"}", "{\"hex\":\"00\"}");
    assert(s_usb_request.payload_length == 1 && s_usb_request.payload[0] == 0xab);
    s_usb_reply.payload_length = 32;
    for (unsigned i = 0; i < 32; ++i) {
        s_usb_reply.payload[i] = (uint8_t)(31 - i);
    }
    s_usb_reply.payload[0] = 0xf0;
    exchange(id++, method,
             "{\"hex\":\"000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F\"}",
             "{\"hex\":\"f01e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100\"}");
    assert(s_usb_request.payload_length == 32);
    for (unsigned i = 0; i < 32; ++i) {
        assert(s_usb_request.payload[i] == i);
    }
    /* Reject invalid BSP replies without truncating them or exceeding the buffer. */
    s_usb_reply.payload_length = 0;
    exchange(id++, method, "{\"hex\":\"ab\"}", "invalid_response");
    s_usb_reply.payload_length = 33;
    exchange(id++, method, "{\"hex\":\"ab\"}", "invalid_response");
    puts("PASS TX USB variable replies and opaque 1..32 byte payloads");
}

static void test_usb_deadlines(void)
{
    fresh_binding();
    const char *method = "usb.control.exchange";
    const char *short_wait = "{\"hex\":\"ab\",\"timeout_ms\":100}";
    const char *long_wait = "{\"timeout_ms\":3000,\"hex\":\"ab\"}";
    unsigned calls = s_usb_calls;
    s_now = UINT32_MAX - 50;
    request(2, method, short_wait);
    s_now += 99;
    request(2, method, short_wait);
    assert(!usb_ctl1_poll() && sv_ctl1_tx_command_active());
    ++s_now;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_command_active());
    expect_tx(2, method, "timeout");
    sv_ctl1_worker_run_one();
    assert(s_usb_calls == calls);

    /* Queue time counts toward the deadline. Changing the budget under the same ID cannot resend. */
    s_usb_timeout_ms = 3000;
    s_usb_reply.payload_length = 1;
    s_usb_reply.payload[0] = 0xcd;
    request(3, method, long_wait);
    s_now += 2999;
    assert(!usb_ctl1_poll() && sv_ctl1_tx_command_active());
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll());
    expect_tx(3, method, "{\"hex\":\"cd\"}");
    exchange(3, method, short_wait, "id_reused");
    assert(s_usb_calls == calls + 1);
    s_usb_timeout_ms = 733;
    exchange(4, method, "{\"hex\":\"cd00\",\"timeout_ms\":733}", "{\"hex\":\"cd\"}");
    assert(s_usb_request.payload_length == 2 && !memcmp(s_usb_request.payload, "\xcd\x00", 2));
    s_usb_timeout_ms = 1000;
    puts("PASS TX USB per-request deadlines include queue time and survive clock wrap");
}

static void test_usb_control_wire(void)
{
    fresh_binding();
    const char *method = "usb.control.exchange";
    const char *ping = "{\"wire_hex\":\"040101040204091e2aa55a52ade5e100\"}";
    const char *pong = "{\"wire_hex\":\"040101030204091f2aa55aee02f9c600\"}";
    const char *invalid[] = {
        /* Valid CRCs isolate channel, sequence, length, version, PING and direction checks. */
        "{\"wire_hex\":\"040102040204091e2aa55a7ba14af800\"}",  /* OTA */
        "{\"wire_hex\":\"04010504020409014c4f47bf2fe2a000\"}",  /* LOG */
        "{\"wire_hex\":\"040106040204091e2aa55a4863852600\"}",  /* SHIP */
        "{\"wire_hex\":\"030101010204091e2aa55a3f2ff8c000\"}",  /* zero sequence */
        "{\"wire_hex\":\"040101040203091e2aa55aff51ac6700\"}",  /* declared length of 3 bytes */
        "{\"wire_hex\":\"040201040204091e2aa55a4c57f3b900\"}",  /* version 2 */
        "{\"wire_hex\":\"040101040204041e2aa505b95f22db00\"}",  /* PING magic */
        pong,
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e000\"}",  /* CRC */
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e101\"}",  /* missing delimiter */
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e1\"}",
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e10000\"}",
        "{\"wire_hex\":\"00040101040204091e2aa55a52ade5e100\"}", /* Leading delimiter. */
        "{\"wire_hex\":\"ff00040101040204091e2aa55a52ade5e100\"}",
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e100ff\"}",
        "{\"wire_hex\":\"040101050201061e96163efd00\"}", /* 1 B PING */
        "{\"wire_hex\":\"040101050201061f9595550f00\"}", /* 1 B PONG */
        "{\"wire_hex\":\"040101050205051e2aa55a0558e6bf7e00\"}",
        "{\"wire_hex\":\"0401010501010574e36c2600\"}", /* Empty payload. */
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e100040101040204091e2aa55a52ade5e100\"}",
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e100\",\"hex\":\"1e2aa55a\"}",
        "{\"wire_hex\":\"040101040204091e2aa55a52ade5e100\",\"seq\":4}",
    };
    unsigned id = 2;
    const unsigned inits = s_usb_init_calls, calls = s_usb_calls;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        exchange(id++, method, invalid[i], "invalid_argument");
    }
    /* The JSON layer rejects strings over 64 scalars before dispatch to the worker. */
    request(id, method,
            "{\"wire_hex\":\"06010121431502a0180102030405060708090a0b0c0d0e0f10111213eca30e1700\"}");
    expect("{\"id\":0,\"target\":\"ESP32P4\",\"method\":\"sys.frame.reject\","
           "\"error\":{\"code\":\"bad_frame\",\"retryable\":false}}");
    assert(s_usb_init_calls == inits && s_usb_calls == calls);

    /* TX assigns PONG sequence 3. Preserve it instead of using request sequence 4 or the CTL1 ID. */
    s_usb_reply.sequence = 3;
    s_usb_reply.payload_length = 4;
    memcpy(s_usb_reply.payload, "\x1f\x2a\xa5\x5a", 4);
    exchange(id, method, ping, pong);
    assert(s_usb_request.sequence == 4 && s_usb_request.payload_length == 4);
    assert(memcmp(s_usb_request.payload, "\x1e\x2a\xa5\x5a", 4) == 0);
    exchange(id, method, ping, pong);
    exchange(id++, method, "{\"hex\":\"1e2aa55a\"}", "id_reused");
    assert(s_usb_init_calls == inits + 1 && s_usb_calls == calls + 1);

    const char *command = "{\"wire_hex\":\"0601018EFF0402AB07FF1253196B9500\"}";
    s_usb_reply.sequence = 0xff8e;
    memcpy(s_usb_reply.payload, "\x00\xfe\x22\x03", 4);
    exchange(id++, method, command, "{\"wire_hex\":\"0601018eff040108fe2203ed24d4a900\"}");
    assert(s_usb_request.sequence == 0xff8e);
    assert(memcmp(s_usb_request.payload, "\xab\x00\xff\x12", 4) == 0);
    s_transport = ESP_ERR_TIMEOUT;
    s_issued = true;
    exchange(id++, method, ping, "timeout");
    exchange(id++, method, command, "outcome_unknown");
    s_issued = false;
    s_transport = ESP_OK;

    s_usb_timeout_ms = 100;
    s_usb_reply.sequence = 5;
    s_usb_reply.payload_length = 1;
    s_usb_reply.payload[0] = 0;
    exchange(id++, method, "{\"wire_hex\":\"04010105020106ab4370da7a00\",\"timeout_ms\":100}",
             "{\"wire_hex\":\"0401010502010105de6e184100\"}");
    assert(s_usb_request.sequence == 5 && s_usb_request.payload_length == 1);
    assert(s_usb_request.payload[0] == 0xab);
    s_usb_timeout_ms = 1000;
    s_usb_reply.sequence = 0x4321;
    s_usb_reply.payload_length = 32;
    s_usb_reply.payload[0] = 0xb0;
    for (unsigned i = 1; i < 32; ++i) {
        s_usb_reply.payload[i] = (uint8_t)(i - 1);
    }
    exchange(id++, method,
             "{\"wire_hex\":\"06010121431402A0170102030405060708090A0B0C0D0E0F1011122334494300\"}",
             "{\"wire_hex\":\"06010121432002b0230102030405060708090a0b0c0d0e0f101112"
             "131415161718191a1b1c1d1e30a827e500\"}");
    assert(s_usb_request.sequence == 0x4321 && s_usb_request.payload_length == 20);
    assert(s_usb_request.payload[0] == 0xa0 && s_usb_request.payload[19] == 18);
    puts("PASS TX USB wire CDC framing, strict channel, original sequences and replay");
}
#endif

#if SV_CTL1_TX_CONTROL_ENABLED
static void test_methods(void)
{
    fresh_binding();
    const struct {
        const char *method, *args;
        uint8_t action, arg;
        uint16_t value;
        const char *body;
    } vectors[] = {
        {"diag.cursor.read", "{\"channel\":1}", 0x4f, 1, 0, "{\"channel\":1,\"cursor\":0}"},
        {"diag.cursor.read", "{\"channel\":5}", 0x4f, 5, 65535, "{\"channel\":5,\"cursor\":65535}"},
        {"diag.cursor.read", "{\"channel\":6}", 0x4f, 6, 42, "{\"channel\":6,\"cursor\":42}"},
        {"diag.link.ping", "{}", 0x1e, 0, 0, "{\"token\":42}"},
        {"settings.led.read", "{}", 0x40, 0, 0x10, "{\"enabled\":false}"},
        {"settings.led.set", "{\"enabled\":true}", 0x41, 1, 0x11, "{\"enabled\":true}"},
        {"settings.led.set", "{\"enabled\":false}", 0x41, 0, 0x10, "{\"enabled\":false}"},
        {"settings.haptic.read", "{}", 0x33, 0xff, 0x10, "{\"enabled\":false}"},
        {"settings.haptic.read", "{}", 0x33, 0xff, 0x11, "{\"enabled\":true}"},
        {"settings.haptic.set", "{\"enabled\":false}", 0x33, 0, 0x10, "{\"enabled\":false}"},
        {"settings.haptic.set", "{\"enabled\":true}", 0x33, 1, 0x11, "{\"enabled\":true}"},
        {"settings.inactivity.set", "{\"minutes\":0}", 0x18, 0, 0, "{\"minutes\":0}"},
        {"settings.inactivity.set", "{\"minutes\":255}", 0x18, 255, 255, "{\"minutes\":255}"},
        {"settings.inactivity.read", "{}", 0x16, 0, 30, "{\"minutes\":30}"},
        {"status.voltage.read", "{}", 0x14, 0, 4000, "{\"valid\":true,\"voltage_mv\":4000}"},
        {"status.voltage.read", "{}", 0x14, 0, 65535, "{\"valid\":false}"},
        {"haptic.effect.play", "{\"effect\":1}", 0x31, 1, 1, "{\"result\":1}"},
        {"haptic.effect.play", "{\"effect\":4}", 0x31, 4, 1, "{\"result\":1}"},
        {"haptic.effect.stop", "{}", 0x32, 0, 0, "{\"result\":0}"},
        {"haptic.effect.read", "{}", 0x30, 0, 0x14, "{\"result\":20}"},
        {"imu.stream.open", "{}", 0x21, 0, 1, "{\"result\":1}"},
        {"imu.stream.read", "{}", 0x20, 0, 0x12, "{\"result\":18}"},
        {"imu.stream.close", "{}", 0x22, 0, 0, "{\"result\":0}"},
        {"imu.calibration.start", "{}", 0x23, 0, 0, "{\"result\":0}"},
        {"imu.calibration.restart", "{}", 0x24, 0, 1, "{\"result\":1}"},
        {"imu.calibration.read", "{}", 0x26, 0, 101, "{\"result\":101}"},
        {"imu.calibration.cancel", "{}", 0x25, 0, 0, "{\"result\":0}"},
    };
    unsigned id = 2;
    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); ++i) {
        unsigned calls = s_calls;
        s_result = (sv_mic_tx_reply_t){.value = vectors[i].value, .transaction = 42};
        exchange(id++, vectors[i].method, vectors[i].args, vectors[i].body);
        assert(s_calls == calls + 1 && s_action == vectors[i].action && s_arg == vectors[i].arg);
    }

    s_result = (sv_mic_tx_reply_t){.value = 83, .flags = 67};
    exchange(id++, "status.battery.refresh", "{}", "{\"valid\":true,\"percent\":83,\"flags\":67}");
    assert(s_action == 0x11 && s_arg == 0);
    s_result = (sv_mic_tx_reply_t){.value = 255, .flags = 2};
    exchange(id++, "status.battery.refresh", "{}", "{\"valid\":false,\"flags\":2}");
    unsigned calls = s_calls;
    exchange(id++, "status.battery.refresh", "{\"seq\":1}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{\"channel\":3}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{\"channel\":257}", "invalid_argument");
    exchange(id++, "diag.cursor.read", "{\"channel\":6,\"tag\":1}", "invalid_argument");
    exchange(id++, "settings.led.set", "{\"enabled\":1}", "invalid_argument");
    exchange(id++, "settings.led.set", "{\"enabled\":true,\"x\":0}", "invalid_argument");
    exchange(id++, "settings.haptic.read", "{\"enabled\":true}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{\"enabled\":255}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{\"enabled\":\"false\"}", "invalid_argument");
    exchange(id++, "settings.haptic.set", "{\"enabled\":false,\"x\":0}", "invalid_argument");
    exchange(id++, "settings.inactivity.set", "{\"minutes\":256}", "invalid_argument");
    exchange(id++, "settings.inactivity.set", "{\"minutes\":4294967296}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{\"effect\":0}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{\"effect\":5}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{\"effect\":\"1\"}", "invalid_argument");
    exchange(id++, "haptic.effect.play", "{}", "invalid_argument");
    exchange(id++, "imu.stream.open", "{\"rate_hz\":52}", "invalid_argument");
    exchange(id++, "imu.sample.read", "{\"index\":0}", "invalid_argument");
    exchange(id++, "imu.sample.changed", "{}", "unsupported_method");
    exchange(id++, "status.hall.read", "{}", "unsupported_method");
    assert(s_calls == calls);
    puts("PASS AUX method routing, payloads and argument bounds");
}

static void test_tx_command_policy(void)
{
    /* Check each registered asynchronous method, including reads and writes on opcode 0x33. */
    static const struct {
        const char *name;
        bool read_only;
        bool allow_imu;
    } expected[] = {
        {"diag.cursor.read", true, true},
        {"diag.link.ping", true, true},
        {"haptic.custom.play", false, true},
        {"haptic.effect.play", false, true},
        {"haptic.effect.read", true, true},
        {"haptic.effect.stop", false, true},
        {"imu.calibration.cancel", false, false},
        {"imu.calibration.read", true, false},
        {"imu.calibration.restart", false, false},
        {"imu.calibration.start", false, false},
        {"imu.stream.close", false, false},
        {"imu.stream.open", false, false},
        {"imu.stream.read", true, false},
        {"settings.haptic.read", true, true},
        {"settings.haptic.set", false, false},
        {"settings.inactivity.read", true, true},
        {"settings.inactivity.set", false, false},
        {"settings.led.read", true, true},
        {"settings.led.set", false, false},
        {"status.battery.refresh", true, true},
        {"status.voltage.read", true, true},
#if TEST_USB_CONTROL_ENABLED
        {"usb.control.exchange", false, false},
#endif
    };
    sv_ctl1_device_t device;
    usb_ctl1_describe_device(&device);
    size_t count = 0;
    for (size_t i = 0; i < device.method_count; ++i) {
        const sv_ctl1_method_t *method = &device.methods[i];
        if (!method->timeout_ms || strcmp(method->target, "TX") != 0) {
            assert(!sv_ctl1_tx_allows_imu_events(method->handle));
            assert(!sv_ctl1_tx_is_query(method->handle));
            continue;
        }
        assert(count < sizeof(expected) / sizeof(expected[0]));
        assert(strcmp(method->name, expected[count].name) == 0);
        assert(sv_ctl1_tx_is_query(method->handle) == expected[count].read_only);
        assert(sv_ctl1_tx_allows_imu_events(method->handle) == expected[count].allow_imu);
        ++count;
    }
    assert(count == sizeof(expected) / sizeof(expected[0]));
    puts("PASS independent TX access and IMU delivery policies for all registered methods");
}
#endif

static void test_tx_discovery(void)
{
    fresh_binding();
    const char *entries[] = {
#if CONFIG_SLASHVIBE_MIC_TX_AUX
        "{\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\"}",
        "{\"target\":\"TX\",\"method\":\"haptic.custom.play\"}",
        "{\"target\":\"TX\",\"method\":\"settings.haptic.read\"}",
        "{\"target\":\"TX\",\"method\":\"settings.haptic.set\"}",
#endif
        "{\"target\":\"TX\",\"method\":\"status.battery.read\"}",
#if CONFIG_SLASHVIBE_MIC_TX_AUX
        "{\"target\":\"TX\",\"method\":\"status.battery.refresh\"}",
#endif
        "{\"target\":\"TX\",\"method\":\"status.dock.changed\"}",
        "{\"target\":\"TX\",\"method\":\"status.dock.read\"}",
#if CONFIG_SLASHVIBE_TX_HALL
        "{\"target\":\"TX\",\"method\":\"status.hall.read\"}",
#endif
#if CONFIG_SLASHVIBE_MIC_TX_AUX
        "{\"target\":\"TX\",\"method\":\"status.voltage.read\"}",
#endif
#if TEST_USB_CONTROL_ENABLED
        "{\"target\":\"TX\",\"method\":\"usb.control.capabilities\"}",
        "{\"target\":\"TX\",\"method\":\"usb.control.exchange\"}",
#endif
    };
    uint32_t cursor = 0;
    unsigned found = 0;
    for (unsigned id = 2; ; ++id) {
        char request_json[128];
        snprintf(request_json, sizeof(request_json),
                 "{\"id\":%u,\"target\":\"ESP32P4\",\"method\":\"sys.protocol.list\","
                 "\"args\":{\"cursor\":%u}}", id, (unsigned)cursor);
        feed(request_json);
        sv_ctl1_value_t reply = {s_last, strlen(s_last)};
        sv_ctl1_value_t ok = sv_ctl1_json_member(reply, "ok");
        assert(ok.size);
#if !CONFIG_SLASHVIBE_MIC_TX_AUX
        assert(!strstr(s_last, "imu.") && !strstr(s_last, "haptic."));
        assert(!strstr(s_last, "status.battery.refresh") && !strstr(s_last, "status.voltage.read"));
#endif
#if !CONFIG_SLASHVIBE_TX_HALL
        assert(!strstr(s_last, "status.hall.read"));
#endif
#if !TEST_USB_CONTROL_ENABLED
        assert(!strstr(s_last, "usb.control."));
#endif
        for (unsigned i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i) {
            if (strstr(s_last, entries[i])) {
                assert(i == found);
                ++found;
            }
        }
        sv_ctl1_value_t next = sv_ctl1_json_member(ok, "next_cursor");
        if (!next.size) {
            break;
        }
        uint32_t previous = cursor;
        assert(sv_ctl1_json_uint(next, &cursor) && cursor > previous && id < 32);
    }
    assert(found == sizeof(entries) / sizeof(entries[0]));
    puts("PASS TX method discovery across protocol pages");
}

#if SV_CTL1_TX_CONTROL_ENABLED
static void test_haptic(void)
{
    fresh_binding();
    const char *play = "haptic.custom.play";
    const char *minimum = "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,"
                          "\"count\":1,\"interval_ms\":0}";
    const char *maximum = "{\"strength\":100,\"frequency_hz\":185,\"duration_ms\":45,"
                          "\"count\":3,\"interval_ms\":250}";
    const char *reordered = "{\"count\":3,\"interval_ms\":250,\"duration_ms\":45,"
                            "\"strength\":100,\"frequency_hz\":185}";
    const char *accepted = "{\"result\":1}";
    unsigned calls = s_calls;
    s_result = (sv_mic_tx_reply_t){.value = 1};
    exchange(2, play, minimum, accepted);
    assert(s_action == 0x34 && s_custom.strength == 1 && s_custom.frequency_hz == 165 &&
           s_custom.duration_ms == 10 && s_custom.count == 1 && s_custom.interval_ms == 0);
    request(3, play, maximum);
    request(3, play, reordered);
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll());
    expect_tx(3, play, accepted);
    assert(s_action == 0x34 && s_custom.strength == 100 && s_custom.frequency_hz == 185 &&
           s_custom.duration_ms == 45 && s_custom.count == 3 && s_custom.interval_ms == 250);
    exchange(3, play, reordered, accepted);
    exchange(3, play, minimum, "id_reused");
    assert(s_calls == calls + 2);

    s_result.error = 0x85;
    exchange(4, play, minimum, "haptic_disabled");
    s_result.error = 0;
    s_transport = ESP_ERR_TIMEOUT;
    exchange(5, play, minimum, "timeout");
    s_issued = true;
    exchange(6, play, minimum, "outcome_unknown");
    exchange(6, play, minimum, "outcome_unknown");
    assert(s_calls == calls + 5);
    exchange(7, "settings.haptic.read", "{}", "timeout");
    exchange(8, "settings.haptic.set", "{\"enabled\":false}", "outcome_unknown");
    s_transport = ESP_OK;
    s_late = true;
    s_result.value = 0x11;
    exchange(9, "settings.haptic.read", "{}", "timeout");
    exchange(10, "settings.haptic.set", "{\"enabled\":true}", "outcome_unknown");
    s_late = s_issued = false;
    s_result.value = 1;

    const char *invalid[] = {
        "{}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"raw\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"interval_ms\":0,\"tid\":1}",
        "{\"strength\":257,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":\"165\",\"duration_ms\":10,\"count\":1,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":9,\"count\":1,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":true,\"interval_ms\":0}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":1,\"interval_ms\":45}",
        "{\"strength\":1,\"frequency_hz\":165,\"duration_ms\":10,\"count\":2,\"interval_ms\":44}",
    };
    calls = s_calls;
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        exchange(11 + i, play, invalid[i], "invalid_argument");
    }
    assert(s_calls == calls);
    puts("PASS haptic switch and custom play, bounds, exact replay and issued timeout semantics");
}

static void test_errors(void)
{
    fresh_binding();
    const struct {
        uint8_t error;
        const char *code;
    } errors[] = {
        {1, "invalid_argument"}, {2, "apply_failed"}, {3, "persist_failed"},
        {0x80, "invalid_argument"}, {0x81, "unsupported_method"}, {0x82, "busy"},
        {0x83, "device_failed"}, {0x84, "stale_transaction"}, {0x85, "haptic_disabled"},
        {0xfe, "invalid_response"},
    };
    unsigned id = 2;
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        s_result.error = errors[i].error;
        if (s_result.error < 4) {
            exchange(id++, "settings.inactivity.set", "{\"minutes\":1}", errors[i].code);
        } else {
            exchange(id++, "haptic.effect.play", "{\"effect\":1}", errors[i].code);
        }
    }
    s_result = (sv_mic_tx_reply_t){0};
    unsigned calls = s_calls;
    s_legacy_busy = true;
    exchange(id++, "settings.led.read", "{}", "busy");
    s_legacy_busy = false;
    s_pairing = true;
    exchange(id++, "imu.stream.close", "{}", "busy");
    s_pairing = false;
    s_updating = true;
    exchange(id++, "settings.led.read", "{}", "busy");
    s_updating = false;
    assert(s_calls == calls);

    s_transport = ESP_ERR_INVALID_STATE;
    exchange(id++, "imu.stream.close", "{}", "busy");
    s_transport = ESP_FAIL;
    exchange(id++, "imu.stream.close", "{}", "unavailable");
    s_transport = ESP_ERR_TIMEOUT;
    exchange(id++, "imu.calibration.restart", "{}", "timeout");
    s_issued = true;
    exchange(id++, "status.battery.refresh", "{}", "timeout");
    exchange(id++, "diag.cursor.read", "{\"channel\":5}", "timeout");
    exchange(id++, "imu.stream.read", "{}", "timeout");
    exchange(id++, "imu.calibration.restart", "{}", "outcome_unknown");
    s_transport = ESP_ERR_INVALID_STATE;
    exchange(id++, "imu.stream.open", "{}", "outcome_unknown");
    s_issued = false;
    s_transport = ESP_OK;
    puts("PASS device errors, maintenance exclusion and issued/unissued errors");
}

static void test_replay_and_deadline(void)
{
    fresh_binding();
    const char *play = "haptic.effect.play";
    const char *arg = "{\"effect\":2}";
    const char *reordered =
        "{ \"args\": {\"effect\": 2}, \"target\":\"TX\", \"method\":\"haptic.effect.play\",\"id\":2}";
    unsigned before = s_sent;
    unsigned calls = s_calls;
    s_result.value = 1;
    request(2, play, arg);
    feed(reordered);
    assert(s_sent == before && s_calls == calls && sv_ctl1_tx_command_active());
    request(2, play, "{\"effect\":1}");
    expect_tx(2, play, "id_reused");
    request(3, "imu.stream.open", "{}");
    expect_tx(3, "imu.stream.open", "busy");
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll());
    expect_tx(2, play, "{\"result\":1}");
    feed(reordered);
    expect_tx(2, play, "{\"result\":1}");
    request(2, play, "{\"effect\":3}");
    expect_tx(2, play, "id_reused");
    assert(!sv_ctl1_tx_command_active() && s_calls == calls + 1 && s_sent == before + 5);

    /* A queued job expires before it starts, even when the 32-bit clock wraps. */
    s_now = UINT32_MAX - 100;
    request(4, play, arg);
    s_now += SV_CTL1_TX_BUDGET_MS - 1;
    assert(!usb_ctl1_poll() && sv_ctl1_tx_command_active());
    ++s_now;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_command_active());
    expect_tx(4, play, "timeout");
    sv_ctl1_worker_run_one();
    assert(s_calls == calls + 1);

    /* CDC cancels a dispatched job at its deadline. Late success must preserve the unknown outcome. */
    s_issued = s_expire = true;
    exchange(5, play, arg, "outcome_unknown");
    s_expire = s_issued = false;
    exchange(5, play, arg, "outcome_unknown");
    assert(s_calls == calls + 2);
    s_expire = true;
    exchange(6, "status.battery.refresh", "{}", "timeout");
    exchange(7, "imu.stream.read", "{}", "timeout");
    s_expire = false;
    s_late = true;
    exchange(8, "diag.cursor.read", "{\"channel\":6}", "timeout");
    exchange(9, play, arg, "outcome_unknown");
    s_late = false;
    puts("PASS normalized duplicate IDs, queue timeout and late worker result");
}

static void test_request_cache_boundary(void)
{
    fresh_binding();
    const unsigned calls = s_calls;
    const char *play = "haptic.effect.play";
    const char *args = "{\"effect\":2}";
    /* Malformed arguments leave the ID free. An accepted ID cannot start a different method. */
    request(2, play, "[]");
    expect_tx(2, play, "bad_request");
    s_result = (sv_mic_tx_reply_t){.value = 1};
    exchange(2, play, args, "{\"result\":1}");
    request(2, "haptic.effect.stop", "{}");
    expect_tx(2, "haptic.effect.stop", "id_reused");
    for (unsigned id = 3; id < 2 + SV_CTL1_CACHE_SLOTS; ++id) {
        request(id, "diag.memory.read", "{}");
        expect_tx(id, "diag.memory.read", "unsupported_target");
    }
    exchange(2, play, args, "{\"result\":1}");
    request(2 + SV_CTL1_CACHE_SLOTS, "unknown.test.read", "{}");
    request(2, play, args);
    expect_tx(2, play, "expired_id");
    assert(s_calls == calls + 1);
    puts("PASS cached PLAY expires without replay or a second TX transaction");
}

static void test_pending_replay(void)
{
    fresh_binding();
    const char *method = "status.battery.refresh";
    const char *body = "{\"valid\":true,\"percent\":57,\"flags\":1}";
    unsigned before = s_sent;
    unsigned calls = s_calls;
    uint32_t failures = usb_ctl1_tx_failures();
    s_result = (sv_mic_tx_reply_t){.value = 57, .flags = 1};
    s_writer = ESP_ERR_NOT_FINISHED;
    request(2, method, "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    for (unsigned i = 0; i < 2; ++i) {
        s_now += 80;
        request(2, method, "{}");
    }
    assert(s_sent == before && usb_ctl1_tx_failures() == failures);
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    expect_tx(2, method, body);
    exchange(2, method, "{}", body);
    assert(s_calls == calls + 1);
    exchange(3, method, "{}", body);
    assert(s_calls == calls + 2);

    /* Replays must not extend the original reply's 250 ms deadline. */
    s_writer = ESP_ERR_NOT_FINISHED;
    request(3, method, "{}");
    s_now += 249;
    request(3, method, "{}");
    ++s_now;
    assert(!usb_ctl1_poll() && usb_ctl1_tx_failures() == failures + 1);
    s_writer = ESP_OK;
    exchange(3, method, "{}", body);
    assert(s_calls == calls + 2);

    /* A worker reserves the second slot. Once full, both replies can be replayed. */
    before = s_sent;
    s_writer = ESP_ERR_NOT_FINISHED;
    request(3, method, "{}");
    request(4, method, "{}");
    assert(sv_ctl1_tx_command_active());
    request(3, method, "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    request(4, method, "{}");
    request(3, method, "{}");
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == before + 2 && s_calls == calls + 3);
    expect_tx(4, method, body);

    /* A conflicting request has the same ID but needs its own error reply. */
    s_writer = ESP_ERR_NOT_FINISHED;
    request(4, method, "{}");
    request(4, method, "{\"seq\":1}");
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == before + 4 && s_calls == calls + 3);
    expect_tx(4, method, "id_reused");
    puts("PASS pending reply deduplication, writer recovery and original deadline");
}

static void test_generation(void)
{
    fresh_binding();
    s_result = (sv_mic_tx_reply_t){.value = 1};
    unsigned before = s_sent;
    unsigned calls = s_calls;
    request(2, "imu.stream.open", "{}");
    ++s_generation;
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == before && s_calls == calls);
    usb_ctl1_reset();
    request(2, "imu.stream.open", "{}");
    expect_tx(2, "imu.stream.open", "unavailable");
    hello();

    s_disconnect = true;
    before = s_sent;
    request(2, "imu.stream.open", "{}");
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == before && !sv_ctl1_tx_command_active());
    s_disconnect = false;
    hello();
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    assert(s_calls == calls + 2);
    puts("PASS stale generation dropped before and during TX exchange");
}

static void test_i2s(void)
{
    fresh_binding();
    s_capture = (sv_mic_capture_stats_t){
        .generation = 7, .input_rate_hz = 32000, .i2s_frames = 320000,
    };
    feed("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"args\":{}}");
    expect("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"ok\":"
           "{\"generation\":7,\"rate_hz\":32000,\"frames\":320000,\"timeouts\":0,\"errors\":0}}");
    s_capture.window = (sv_mic_i2s_window_t){
        .duration_us = 500000, .frames = 16000, .dma_hz = 32000, .age_ms = 3,
        .left_peak = 36, .right_peak = 36, .left_rms_milli = 1200, .right_rms_milli = 1200,
    };
    feed("{\"id\":3,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"args\":{}}");
    expect("{\"id\":3,\"target\":\"ESP32P4\",\"method\":\"diag.i2s.read\",\"ok\":"
           "{\"generation\":7,\"rate_hz\":32000,\"frames\":320000,\"timeouts\":0,\"errors\":0,"
           "\"window\":{\"duration_us\":500000,\"frames\":16000,\"dma_hz\":32000,\"age_ms\":3,"
           "\"left_peak\":36,\"right_peak\":36,\"left_rms_milli\":1200,\"right_rms_milli\":1200,"
           "\"different_frames\":0}}}");
    char small[100];
    assert(strcmp(sv_ctl1_i2s(NULL, (sv_ctl1_value_t){"{}", 2}, small, sizeof(small)),
                  "too_large") == 0);
    puts("PASS I2S capture window and legacy response");
}
#endif

static void expect_battery_fields(void)
{
    assert(strstr(s_last, "\"percent\":87,"));
#if CONFIG_SLASHVIBE_MIC_TX_AUX
    assert(strstr(s_last, "\"flags\":3,"));
#else
    assert(!strstr(s_last, "\"flags\":"));
#endif
}

static void test_dock_pause_source(void)
{
    fresh_binding();
    s_tx_owned = true;
    s_tx_recent = true;
    assert(!usb_ctl1_poll() && s_dock_ota_active);
    /* A pending QUERY or stale maintenance owner alone cannot extend the pause. */
    s_tx_recent = false;
    assert(!usb_ctl1_poll() && !s_dock_ota_active);
    s_tx_owned = false;
    s_updating = true;
    assert(!usb_ctl1_poll() && s_dock_ota_active);
    s_updating = false;
    assert(!usb_ctl1_poll() && !s_dock_ota_active);
    puts("PASS dock pause follows Screen updates and recent TX update activity");
}

static void test_battery(void)
{
    fresh_binding();
    s_battery = (sv_mic_tx_battery_t){
        .sample = {.freshness = SV_MIC_FRESH, .age_ms = 9},
        .valid = true, .percent = 87, .external_power = true, .flags = 3,
    };
    request(2, "status.battery.read", "{}");
    expect_battery_fields();
    s_now += 250;
    assert(!usb_ctl1_poll() && strstr(s_last, "status.battery.changed"));
    expect_battery_fields();
    unsigned before = s_sent;
    s_now += 250;
    assert(!usb_ctl1_poll() && s_sent == before);
    s_battery.flags |= 64;
    s_now += 250;
    assert(!usb_ctl1_poll());
#if CONFIG_SLASHVIBE_MIC_TX_AUX
    assert(s_sent == before + 1 && strstr(s_last, "\"flags\":67,"));
#else
    assert(s_sent == before);
#endif
    s_battery = (sv_mic_tx_battery_t){0};
    puts("PASS battery flags and weak external power change");
}

#if SV_CTL1_TX_CONTROL_ENABLED
static void test_samples(void)
{
    fresh_binding();
    s_sample = (sv_mic_imu_snapshot_t){0};
    exchange(2, "imu.sample.read", "{}", "{\"freshness\":\"no_sample\"}");
    s_sample_status = ESP_FAIL;
    exchange(3, "imu.sample.read", "{}", "unavailable");
    s_sample_status = ESP_OK;
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH, .age_ms = 5},
        .axes = {.sequence = 255, .ax = INT16_MIN, .ay = 0, .az = INT16_MAX,
                 .gx = -1250, .gy = 24, .gz = -1},
        .received = 51, .gaps = 2, .streaming = true, .stream_generation = s_generation - 1,
    };
    const char *body = "{\"freshness\":\"fresh\",\"age_ms\":5,\"sample_sequence\":255,"
        "\"received\":51,\"gaps\":2,\"ax\":-32768,\"ay\":0,\"az\":32767,"
        "\"gx\":-1250,\"gy\":24,\"gz\":-1}";
    exchange(4, "imu.sample.read", "{}", "{\"freshness\":\"no_sample\"}");
    unsigned before = s_sent;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before); /* A previous session opened the stream. */
    s_sample.stream_generation = s_generation;
    s_now += 20;
    s_writer = ESP_ERR_NOT_FINISHED;
    unsigned attempts = s_attempts;
    assert(!usb_ctl1_poll() && s_attempts == attempts + 1 && s_sent == before);
    s_writer = ESP_OK;
    ++s_now;
    assert(!usb_ctl1_poll() && s_attempts == attempts + 1);
    ++s_now;
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    char expected[512];
    snprintf(expected, sizeof(expected),
             "{\"id\":0,\"target\":\"TX\",\"method\":\"imu.sample.changed\",\"seq\":1,\"event\":%s}",
             body);
    expect(expected);
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 1); /* Suppress duplicate samples. */

    /* Empty polls preserve the send opportunity. Samples can flow while PING
     * is pending but must yield to a blocked reply. */
    ++s_now;
    s_sample.received = 52;
    unsigned reads = s_reads;
    request(5, "diag.link.ping", "{}");
    assert(!usb_ctl1_poll() && s_reads == reads + 1 && s_sent == before + 2);
    assert(strstr(s_last, "\"seq\":2,\"event\":") && strstr(s_last, "\"received\":52,"));
    s_writer = ESP_ERR_NOT_FINISHED;
    s_result.transaction = 8;
    sv_ctl1_worker_run_one();
    s_now += 20;
    assert(usb_ctl1_poll() && s_reads == reads + 1 && s_sent == before + 2);
    s_sample.received = 54;
    s_writer = ESP_OK;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 4);
    assert(strstr(s_last, "\"seq\":3,\"event\":") && strstr(s_last, "\"received\":54,"));
    feed("{\"id\":6,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"streaming\":true,\"received\":54,\"gaps\":2,"));
    assert(strstr(s_last, "\"published\":3,\"coalesced\":1,\"usb_busy\":1,"));
    assert(strstr(s_last, "\"max_interval_ms\":40"));

    s_sample.stamp.freshness = SV_MIC_STALE;
    s_sample.received = 55;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 5);
    s_sample.stamp.freshness = SV_MIC_FRESH;
    fresh_binding();
    before = s_sent;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before);
    s_sample.stream_generation = s_generation;
    s_sample.streaming = false;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before);
    s_sample.streaming = true;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == before + 1 && strstr(s_last, "\"seq\":1,\"event\":"));

    /* A partial frame invalidates the session until the next CDC connection. */
    const uint32_t failures = usb_ctl1_tx_failures();
    ++s_sample.received;
    s_writer = ESP_FAIL;
    s_now += 20;
    assert(!usb_ctl1_poll() && usb_ctl1_tx_failures() == failures + 1);
    s_writer = ESP_OK;
    s_now += 20;
    request(2, "imu.sample.read", "{}");
    assert(!usb_ctl1_poll() && s_sent == before + 1);
    fresh_binding();
    assert(s_sent == before + 2);
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS signed IMU snapshots, fresh generation, bounded retry and writer backpressure");
}

static void test_imu_jitter(void)
{
    const struct {
        unsigned pending, interval, age;
        bool recover;
    } cases[] = {
        {2, 39, 39, true}, {2, 59, 40, true}, {2, 59, 41, false},
        {2, 60, 20, false}, {2, 61, 20, false}, {3, 39, 20, false},
        {10, 39, 1, false}, {10, 200, 1, false},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fresh_binding();
        s_now = UINT32_MAX - 20;
        s_sample = (sv_mic_imu_snapshot_t){
            .stamp = {.freshness = SV_MIC_FRESH}, .streaming = true,
            .stream_generation = s_generation, .received = UINT32_MAX - 1u,
        };
        unsigned sent = s_sent;
        assert(!usb_ctl1_poll() && s_sent == ++sent);
        s_sample.received += cases[i].pending;
        s_sample.has_previous = true;
        s_sample.previous = (sv_ac710_imu_sample_t){.sequence = 255, .ax = -123};
        s_sample.previous_age_ms = cases[i].age;
        s_sample.axes.ax = 456;
        s_now += cases[i].interval;
        s_wait_ms = 10;
        assert(!usb_ctl1_poll() && s_sent == ++sent);
        if (cases[i].recover) {
            assert(s_wait_ms == 1 && strstr(s_last, "\"ax\":-123,"));
            assert(strstr(s_last, "\"sample_sequence\":255,\"received\":4294967295,"));
            ++s_now;
            assert(!usb_ctl1_poll() && s_sent == ++sent);
        }
        assert(strstr(s_last, "\"ax\":456,"));
        assert(!usb_ctl1_poll() && s_sent == sent);
    }
    fresh_binding();
    s_sample.stream_generation = s_generation;
    s_sample.received = 1;
    s_sample.stamp.age_ms = 41;
    unsigned sent = s_sent;
    assert(!usb_ctl1_poll() && s_sent == sent);
    s_sample.stamp.age_ms = 0;
    assert(!usb_ctl1_poll() && s_sent == sent); /* terminal expiry */
    ++s_sample.received;
    s_now = UINT32_MAX;
    s_writer = ESP_ERR_NOT_FINISHED;
    unsigned attempts = s_attempts;
    const unsigned delays[] = {2, 5, 10};
    for (unsigned i = 0; i < 3; ++i) {
        s_wait_ms = 10;
        assert(!usb_ctl1_poll() && s_attempts == ++attempts && s_wait_ms == delays[i]);
        s_now += delays[i] - 1;
        assert(!usb_ctl1_poll() && s_attempts == attempts);
        ++s_now;
    }
    assert(!usb_ctl1_poll() && s_attempts == ++attempts);
    s_writer = ESP_OK;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_attempts == attempts);
    ++s_sample.received;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    s_writer = ESP_ERR_NOT_FINISHED;
    s_sample.received += 2;
    assert(!usb_ctl1_poll() && s_sent == sent);
    s_writer = ESP_OK;
    ++s_now;
    assert(!usb_ctl1_poll() && s_sent == sent);
    ++s_now;
    assert(!usb_ctl1_poll() && s_sent == ++sent && strstr(s_last, "\"received\":5,"));
    feed("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"skipped\":1,\"expired\":1,\"exhausted\":1"));
    /* A new source may reuse both counters. Never emit the old slot. */
    ++s_source;
    s_sample.received = 7;
    sent = s_sent;
    assert(!usb_ctl1_poll() && s_sent == sent + 1 && strstr(s_last, "\"received\":7,"));
    ++s_sample.series;
    s_sample.received = 9;
    assert(!usb_ctl1_poll() && s_sent == sent + 2 && strstr(s_last, "\"received\":9,"));
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS IMU two samples, age/stall boundaries, bursts, BUSY deadlines and wrap");
}

static void test_imu_schedule(void)
{
    fresh_binding();
    feed("{\"id\":2,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"streaming\":false") && strstr(s_last, "\"published\":0,"));
    feed("{\"id\":3,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{\"x\":1}}");
    assert(strstr(s_last, "invalid_argument"));
    unsigned sent = s_sent;
    unsigned calls = s_calls;
    s_now = UINT32_MAX - 8;
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH, .epoch = 11},
        .received = UINT32_MAX, .streaming = true, .stream_generation = s_generation,
    };
    request(4, "haptic.effect.play", "{\"effect\":1}");
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    ++s_sample.received;
    s_wait_ms = 10;
    s_now += 17;
    /* No second 20 ms throttle on an independently received sample. */
    assert(!usb_ctl1_poll() && s_sent == ++sent && strstr(s_last, "\"received\":0,"));
    s_result.value = 1;
    /* A same-ID retry must not trigger a second action. Keep the completion reply separate. */
    request(4, "haptic.effect.play", "{\"effect\":1}");
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && s_sent == ++sent && s_calls == calls + 1);
    expect_tx(4, "haptic.effect.play", "{\"result\":1}");

    request(5, "imu.calibration.read", "{}");
    ++s_sample.received;
    s_now += 20;
    assert(!usb_ctl1_poll() && s_sent == sent);
    s_result.value = 100;
    sv_ctl1_worker_run_one();
    s_updating = true;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    expect_tx(5, "imu.calibration.read", "{\"result\":100}");
    s_updating = false;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    feed("{\"id\":6,\"target\":\"ESP32P4\",\"method\":\"diag.imu.read\",\"args\":{}}");
    assert(strstr(s_last, "\"coalesced\":0") && strstr(s_last, "\"worker_deferred\":1,"));
#if TEST_USB_CONTROL_ENABLED
    /* Unknown opcodes may change TX state. Defer IMU events and send only the latest sample. */
    sent = s_sent;
    request(7, "usb.control.exchange", "{\"hex\":\"bc00\",\"timeout_ms\":3000}");
    s_now += 1200;
    s_sample.received += 60;
    assert(!usb_ctl1_poll() && s_sent == sent && sv_ctl1_tx_command_active());
    s_usb_timeout_ms = 3000;
    s_usb_reply = (slashvibe_tx_usb_control_frame_t){
        .sequence = 42, .payload_length = 2, .payload = {0xbd, 0x00},
    };
    sv_ctl1_worker_run_one();
    s_usb_timeout_ms = 1000;
    s_updating = true;
    assert(!usb_ctl1_poll() && s_sent == ++sent);
    expect_tx(7, "usb.control.exchange", "{\"hex\":\"bd00\"}");
    s_updating = false;
    assert(!usb_ctl1_poll() && s_sent == ++sent && strstr(s_last, "\"received\":61,"));
    assert(!usb_ctl1_poll() && s_sent == sent);
    puts("PASS TX USB waits defer IMU events and resume with the latest sample");
#endif
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS concurrent haptic, IMU control barrier, OTA, clock and counter wrap");
}

static unsigned s_timeline_samples, s_timeline_replies, s_last_received;

static void timeline_frame(void)
{
    /* Send PLAY at the start of each second, accept it at 60 ms, then query
     * its final state 250 ms later. Inspect every frame in the poll so the
     * last IMU event cannot hide an incorrect or missing control reply. */
    unsigned offset = s_now % 1000;
    if (strncmp(s_last, "{\"id\":0,", 8) != 0) {
        bool play = s_timeline_replies % 2 == 0;
        assert(offset == (play ? 60u : 370u));
        expect_tx(3 + s_timeline_replies, play ? "haptic.effect.play" : "haptic.effect.read",
                  play ? "{\"result\":1}" : "{\"result\":16}");
        ++s_timeline_replies;
        return;
    }
    /* Count each distinct sample once. Preserve upstream sequence gaps and wraparound. */
    assert(s_sample.received > s_last_received);
    char prefix[192];
    snprintf(prefix, sizeof(prefix),
             "{\"id\":0,\"target\":\"TX\",\"method\":\"imu.sample.changed\",\"seq\":%u,"
             "\"event\":{\"freshness\":\"fresh\",\"age_ms\":%u,\"sample_sequence\":%u,"
             "\"received\":%u,\"gaps\":%u,",
             s_timeline_samples + 1, (unsigned)s_sample.stamp.age_ms,
             (unsigned)s_sample.axes.sequence, (unsigned)s_sample.received, (unsigned)s_sample.gaps);
    assert(strncmp(s_last, prefix, strlen(prefix)) == 0);
    s_last_received = s_sample.received;
    ++s_timeline_samples;
}

static void timeline_tick(void)
{
    /* Drop one upstream frame per second at 50 Hz and retain its sequence gap. */
    if (s_now % 1000 == 500) {
        ++s_sample.gaps;
        s_sample.stamp.age_ms += 10;
    } else if (s_now % 20 == 0) {
        s_sample.axes.sequence = (uint8_t)(s_now / 20);
        s_sample.stamp.age_ms = 0;
        ++s_sample.received;
    } else {
        s_sample.stamp.age_ms += 10;
    }
    assert(!usb_ctl1_poll());
    s_now += 10;
}

static void test_imu_timeline(void)
{
    s_now = 0;
    fresh_binding();
    s_mode = 9;
    s_simulate = true;
    s_calibration = 104;
    s_imu_state = s_motor_state = 16;
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    s_sample = (sv_mic_imu_snapshot_t){
        .stamp = {.freshness = SV_MIC_FRESH}, .streaming = true, .stream_generation = s_generation,
    };
    unsigned id = 3;
    s_timeline = true;
    for (unsigned window = 0; window < 60; ++window) {
        unsigned start = s_timeline_samples;
        for (unsigned second = 0; second < 30; ++second) {
            request(id++, "haptic.effect.play", "{\"effect\":1}");
            sv_ctl1_worker_run_one();
            assert(s_now % 1000 == 60 && s_motor_state == 18);
            for (unsigned ms = 60; ms < 310; ms += 10) {
                timeline_tick();
            }
            s_motor_state = 16;
            request(id++, "haptic.effect.read", "{}");
            sv_ctl1_worker_run_one();
            assert(s_now % 1000 == 370);
            for (unsigned ms = 370; ms < 1000; ms += 10) {
                timeline_tick();
            }
        }
        assert(s_now == (window + 1) * 30000);
        assert(s_sample.received == (window + 1) * 1470 && s_sample.gaps == (window + 1) * 30);
        assert(s_timeline_samples - start >= 1440 && s_timeline_samples - start <= 1470);
        assert(s_timeline_replies == (window + 1) * 60);
    }
    s_timeline = false;
    assert(s_op_count[SV_AC710_AUX_HAPTIC_PLAY] == 1800);
    assert(s_op_count[SV_AC710_AUX_HAPTIC_GET_STATE] == 1800);
    s_sample = (sv_mic_imu_snapshot_t){0};
    exchange(id, "imu.stream.close", "{}", "{\"result\":0}");
    assert(s_imu_state == 16);
    memset(s_op_count, 0, sizeof(s_op_count));
    s_mode = 0;
    s_simulate = false;
    printf("PASS virtual IMU 60 x 30 s: %u/%u samples, 1800 PLAY and 1800 state replies\n",
           s_timeline_samples, (unsigned)(60 * 1470));
}

static void test_streaming_ownership(void)
{
    fresh_binding();
    s_simulate = true;
    s_transport = ESP_OK;
    s_mode = 1;
    request(2, "haptic.effect.play", "{\"effect\":1}");
    ++s_source;
    sv_ctl1_worker_run_one();
    assert(!usb_ctl1_poll() && !s_op_count[0x31]);
    expect_tx(2, "haptic.effect.play", "unavailable");
    fresh_binding();
    s_calibration = 104;
    s_imu_state = 16;
    unsigned calls = s_calls;
    exchange(2, "imu.sample.read", "{}", "{\"freshness\":\"no_sample\"}");
    assert(s_calls == calls);
    exchange(3, "imu.stream.open", "{}", "{\"result\":1}");
    exchange(4, "imu.stream.open", "{}", "{\"result\":1}");
    assert(s_op_count[0x20] == 1 && s_op_count[0x26] == 1);
    exchange(5, "haptic.effect.play", "{\"effect\":1}", "{\"result\":1}");
    assert(!sv_ctl1_streaming_cleanup_pending());
    s_mode = 0;
    s_pairing = true;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_command_active() && sv_ctl1_streaming_imu_blocked());
    s_pairing = false;
    assert(!usb_ctl1_poll() && sv_ctl1_tx_command_active());
    sv_ctl1_worker_run_one();
    assert(s_op_count[0x22] == 1 && s_op_count[0x32] == 1 && !sv_ctl1_streaming_cleanup_pending());
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_command_active());

    /* A stream opened in monitor mode can be borrowed while still warming. */
    exchange(6, "imu.stream.open", "{}", "{\"result\":1}");
    s_mode = 2;
    exchange(7, "imu.stream.open", "{}", "{\"result\":1}");
    s_mode = 0;
    assert(!usb_ctl1_poll() && !sv_ctl1_tx_command_active() && s_imu_state == 17);
    exchange(8, "imu.stream.close", "{}", "{\"result\":0}");
    s_mode = 3;
    s_calibration = 25;
    exchange(9, "imu.stream.open", "{}", "busy");
    assert(s_imu_state == 16);
    s_calibration = 100;
    exchange(10, "imu.stream.open", "{}", "{\"result\":1}");
    s_calibration = 50;
    fresh_binding();
    sv_ctl1_worker_run_one();
    assert(s_imu_state == 17 && sv_ctl1_streaming_cleanup_pending());
    s_now += 501;
    s_calibration = 100;
    assert(!usb_ctl1_poll());
    sv_ctl1_worker_run_one();
    assert(s_imu_state == 16 && !sv_ctl1_streaming_cleanup_pending());

    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    ++s_source;
    assert(!usb_ctl1_poll());
    sv_ctl1_worker_run_one();
    assert(s_imu_state == 17 && sv_ctl1_streaming_imu_blocked() && sv_ctl1_streaming_cleanup_failures() == 1);
    s_mode = 0;
    s_simulate = false;
    puts("PASS explicit ownership, borrowed warmup, pairing, CDC cleanup, calibration and source fence");
}

static void test_open_delivery(void)
{
    fresh_binding();
    /* A running TX stream still needs an initial OPEN acknowledgment on this connection. */
    s_sample = (sv_mic_imu_snapshot_t){.streaming = true, .stream_generation = s_generation};
    s_result = (sv_mic_tx_reply_t){.value = 1};
    s_writer = ESP_ERR_NOT_FINISHED;
    request(2, "imu.stream.open", "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    s_sample.stamp.freshness = SV_MIC_FRESH;
    s_sample.received = 1;
    unsigned sent = s_sent, calls = s_calls;
    s_now += 251;
    s_writer = ESP_OK;
    assert(!usb_ctl1_poll() && s_sent == sent && sv_ctl1_streaming_imu_blocked());
    request(2, "imu.stream.open", "{}");
    expect_tx(2, "imu.stream.open", "{\"result\":1}");
    assert(!usb_ctl1_poll() && s_sent == sent + 1 && s_calls == calls);
    ++s_sample.received;
    assert(!usb_ctl1_poll() && s_sent == sent + 2 && s_calls == calls);
    assert(strstr(s_last, "imu.sample.changed"));
    s_sample = (sv_mic_imu_snapshot_t){0};
    puts("PASS dropped OPEN blocks events until the cached ACK reaches CDC");
}

static void start_streaming_test(void)
{
    fresh_binding();
    s_simulate = true;
    s_mode = 1;
    s_calibration = 104;
    s_imu_state = 16;
    s_sample = (sv_mic_imu_snapshot_t){0};
    memset(s_op_count, 0, sizeof(s_op_count));
}

static void expect_sample(bool published)
{
    unsigned before = s_sent;
    s_now += 20;
    if (s_sample.stamp.freshness == SV_MIC_NO_SAMPLE) {
        ++s_sample.series;
    }
    s_sample.stamp = (sv_mic_sample_t){.freshness = SV_MIC_FRESH};
    ++s_sample.received;
    ++s_sample.axes.sequence;
    assert(!usb_ctl1_poll());
    assert(s_sent == before + published);
    if (published) {
        assert(strstr(s_last, SV_CTL1_IMU_EVENT));
    }
}

static void expire_open_reply(unsigned id)
{
    s_writer = ESP_ERR_NOT_FINISHED;
    request(id, "imu.stream.open", "{}");
    sv_ctl1_worker_run_one();
    assert(usb_ctl1_poll());
    s_now += 251;
    s_writer = ESP_OK;
}

static void lose_open_ack(unsigned id)
{
    s_drop_open_ack = true;
    exchange(id, "imu.stream.open", "{}", "outcome_unknown");
    s_drop_open_ack = false;
}

static void test_repeated_open_delivery(void)
{
    start_streaming_test();
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    s_imu_state = 18;
    expect_sample(true);

    /* Expiry of a repeated OPEN reply under a new ID must preserve confirmed delivery. */
    expire_open_reply(3);
    for (unsigned i = 0; i < 100; ++i) {
        expect_sample(true);
    }
    exchange(3, "imu.stream.open", "{}", "{\"result\":0}");
    assert(s_op_count[SV_AC710_AUX_IMU_OPEN_STREAM] == 2);
    expect_sample(true);

    /* A lost radio reply or reader timeout must preserve the current subscription. */
    lose_open_ack(4);
    expect_sample(true);
    s_expire = true;
    exchange(5, "imu.stream.open", "{}", "outcome_unknown");
    s_expire = false;
    expect_sample(true);
    exchange(6, "imu.stream.close", "{}", "{\"result\":0}");

    /* Reopening a closed stream requires a new successful acknowledgment. */
    expire_open_reply(7);
    expect_sample(false);
    exchange(7, "imu.stream.open", "{}", "{\"result\":1}");
    expect_sample(true);
    exchange(8, "imu.stream.close", "{}", "{\"result\":0}");

    /* The local monitor snapshot still exists, but TX reports a closed stream on entry. */
    s_mode = 0;
    exchange(9, "imu.stream.open", "{}", "{\"result\":1}");
    s_imu_state = 16;
    s_mode = 2;
    expire_open_reply(10);
    expect_sample(false);
    exchange(11, "imu.stream.close", "{}", "{\"result\":0}");
    s_mode = 0;
    s_simulate = false;
    puts("PASS repeated OPEN preserves confirmed delivery across USB and radio timeouts");
}

static void test_uncertain_open_cleanup(void)
{
    for (unsigned retry = 0; retry < 2; ++retry) {
        start_streaming_test();
        lose_open_ack(2);
        assert(s_imu_state == 17);
        if (retry) {
            exchange(3, "imu.stream.read", "{}", "{\"result\":17}");
            expect_sample(false);
            exchange(4, "imu.stream.open", "{}", "{\"result\":1}");
            s_imu_state = 18;
            expect_sample(true);
        } else {
            s_calibration = 50;
        }
        s_mode = 0;
        expect_sample(false);
        assert(sv_ctl1_streaming_cleanup_pending());
        if (!retry) {
            sv_ctl1_worker_run_one();
            assert(sv_ctl1_streaming_cleanup_pending() && !s_op_count[SV_AC710_AUX_IMU_CLOSE_STREAM]);
            s_calibration = 100;
            s_now += 501;
            assert(!usb_ctl1_poll());
        }
        sv_ctl1_worker_run_one();
        assert(s_imu_state == 16 && !sv_ctl1_streaming_cleanup_pending());
        assert(s_op_count[SV_AC710_AUX_IMU_CLOSE_STREAM] == 1);
        assert(!sv_ctl1_streaming_cleanup_failures());
        /* After exit, even an old snapshot from this connection must remain fenced. */
        s_sample.streaming = true;
        s_sample.stream_generation = s_generation;
        expect_sample(false);
    }

    /* Query without sending CLOSE if the peer never opened the stream. */
    start_streaming_test();
    lose_open_ack(2);
    s_imu_state = 16;
    s_mode = 0;
    assert(!usb_ctl1_poll() && sv_ctl1_streaming_cleanup_pending());
    sv_ctl1_worker_run_one();
    assert(!sv_ctl1_streaming_cleanup_pending() && !s_op_count[SV_AC710_AUX_IMU_CLOSE_STREAM]);

    /* An uncertain OPEN grants no right to close a pre-existing stream. */
    start_streaming_test();
    s_imu_state = 18;
    lose_open_ack(2);
    s_mode = 0;
    assert(!usb_ctl1_poll() && !sv_ctl1_streaming_cleanup_pending());
    assert(!s_op_count[SV_AC710_AUX_IMU_CLOSE_STREAM]);
    s_simulate = false;
    memset(s_op_count, 0, sizeof(s_op_count));
    puts("PASS unknown OPEN reconciles on exit without closing borrowed streams");
}

static void test_late_open_replay(void)
{
    start_streaming_test();
    expire_open_reply(2);
    exchange(3, "imu.stream.close", "{}", "{\"result\":0}");
    expire_open_reply(4);
    /* Replaying a cached reply for an old ID cannot confirm a later subscription. */
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    expect_sample(false);
    exchange(4, "imu.stream.open", "{}", "{\"result\":1}");
    expect_sample(true);
    assert(s_op_count[SV_AC710_AUX_IMU_OPEN_STREAM] == 2);
    exchange(5, "imu.stream.close", "{}", "{\"result\":0}");
    s_mode = 0;
    s_simulate = false;
    puts("PASS cached OPEN from a closed stream cannot authorize a later subscription");
}

static void test_cleanup_retry_limit(void)
{
    start_streaming_test();
    const uint32_t failures = sv_ctl1_streaming_cleanup_failures();
    exchange(2, "imu.stream.open", "{}", "{\"result\":1}");
    s_transport = ESP_ERR_TIMEOUT;
    s_mode = 0;
    s_now = UINT32_MAX - 249;
    for (unsigned i = 0; i < 4; ++i) {
        if (i) {
            s_now += 499;
            assert(!usb_ctl1_poll() && !sv_ctl1_tx_command_active());
            ++s_now;
        }
        assert(!usb_ctl1_poll() && sv_ctl1_tx_command_active());
        sv_ctl1_worker_run_one();
        assert(sv_ctl1_streaming_imu_blocked());
        assert(sv_ctl1_streaming_cleanup_pending() == (i < 3));
    }
    s_transport = ESP_OK;
    s_now += 500;
    expect_sample(false);
    assert(!sv_ctl1_tx_command_active());
    assert(sv_ctl1_streaming_cleanup_failures() == failures + 1);
    assert(!s_op_count[SV_AC710_AUX_IMU_CLOSE_STREAM]);
    s_simulate = false;
    puts("PASS cleanup retries remain bounded across clock wrap and fence old events");
}

#endif

int main(void)
{
    const usb_ctl1_platform_t platform = {
        .board_name = TEST_BOARD, .reset_name = reset_name,
        .cdc_connected = yes, .display_ready = yes, .periodic_suppressed = no,
        .streaming_session = display_session,
    };
    assert(usb_ctl1_configure_platform(&platform) == ESP_OK);
    test_tx_discovery();
    test_dock_pause_source();
    test_battery();
    test_usb_capabilities();
    test_usb_control();
#if TEST_USB_CONTROL_ENABLED
    test_usb_variable_payloads();
    test_usb_deadlines();
    test_usb_control_wire();
#endif
#if SV_CTL1_TX_CONTROL_ENABLED
    test_methods();
    test_tx_command_policy();
    test_haptic();
    test_errors();
    test_replay_and_deadline();
    test_request_cache_boundary();
    test_pending_replay();
    test_generation();
    test_i2s();
    test_samples();
    test_imu_jitter();
    test_imu_schedule();
    test_open_delivery();
    test_imu_timeline();
    test_repeated_open_delivery();
    test_late_open_replay();
    test_uncertain_open_cleanup();
    test_streaming_ownership();
    test_cleanup_retry_limit();
#endif
}
