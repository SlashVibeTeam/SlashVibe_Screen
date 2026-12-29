#include "sdkconfig.h"
#include "ctl1_v7.h"

#if SV_CTL1_V7_TX
#include "ctl1_mode.h"
#include "hostlink/ctl1_cdc.h"
#include "usb_cdc_runtime.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Ownership lives only on the one control worker. The CDC reader can observe
 * one coherent snapshot, including during disconnect. No lock crosses I/O. */
typedef struct {
    uint32_t cdc, display, source;
} scope_t;

typedef struct {
    scope_t scope;
    bool imu, motor, retired;
    unsigned attempts;
    uint32_t last_ms;
} owner_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static owner_t s_owner;
static uint32_t s_failures;
static scope_t s_command;
static bool s_new_stream;
/* Only the CDC reader handles delivery, including cached same-ID retries. */
static bool s_open_uncertain;
static uint32_t s_open_reply;

static scope_t capture_scope(uint32_t generation)
{
    const usb_ctl1_platform_t *platform = usb_ctl1_platform();
    uint32_t display = platform->streaming_session ? platform->streaming_session() : 0;
    return (scope_t){generation, display, sv_mic_v7_source_generation()};
}

void sv_ctl1_mode_bind(uint32_t generation)
{
    s_command = capture_scope(generation);
}

void sv_ctl1_mode_await_open(uint32_t id, bool uncertain)
{
    s_open_reply = id;
    s_open_uncertain = uncertain;
}

bool sv_ctl1_mode_sent(const char *wire, size_t length)
{
    if (!s_open_reply) {
        return false;
    }
    sv_ctl1_value_t root = {wire, length};
    uint32_t id;
    if (sv_ctl1_json_uint(sv_ctl1_json_member(root, "id"), &id) && id == s_open_reply &&
        sv_ctl1_json_member(root, "ok").size) {
        s_open_reply = 0;
        return true;
    }
    return false;
}

static scope_t current_scope(void)
{
    return capture_scope(usb_cdc_runtime_connection_generation());
}

static bool same(scope_t a, scope_t b)
{
    return a.cdc == b.cdc && a.display == b.display && a.source == b.source;
}

static owner_t snapshot(void)
{
    taskENTER_CRITICAL(&s_lock);
    owner_t owner = s_owner;
    taskEXIT_CRITICAL(&s_lock);
    return owner;
}

static void publish(owner_t owner, bool failed)
{
    taskENTER_CRITICAL(&s_lock);
    s_owner = owner;
    if (failed) {
        ++s_failures;
    }
    taskEXIT_CRITICAL(&s_lock);
}

uint32_t sv_ctl1_mode_failures(void)
{
    taskENTER_CRITICAL(&s_lock);
    uint32_t count = s_failures;
    taskEXIT_CRITICAL(&s_lock);
    return count;
}

/* Both channels use 0x11 for starting and 0x12 for running. */
static bool starting_or_running(int state)
{
    return state == 0x11 || state == 0x12;
}

static bool calibration_idle(int state)
{
    return state >= 100 && state <= 104;
}

static bool expired(owner_t owner)
{
    return (owner.imu || owner.motor) && !same(owner.scope, current_scope());
}

bool sv_ctl1_mode_pending(void)
{
    return expired(snapshot());
}

bool sv_ctl1_mode_due(void)
{
    owner_t owner = snapshot();
    return expired(owner) && (!owner.attempts || usb_ctl1_now_ms() - owner.last_ms >= 500);
}

bool sv_ctl1_mode_imu_blocked(void)
{
    owner_t owner = snapshot();
    return s_open_reply || s_open_uncertain || owner.retired || (owner.imu && expired(owner));
}

bool sv_ctl1_mode_current(void)
{
    return same(s_command, current_scope());
}

static int read_value(const slashvibe_mic_exchange_context_t *ctx, uint8_t op)
{
    sv_mic_v7_reply_t reply;
    bool issued = false;
    if (sv_mic_v7_exchange(op, 0, ctx, &reply, &issued) != ESP_OK || reply.error) {
        return -1;
    }
    return reply.value;
}

const char *sv_ctl1_mode_prepare(uint8_t action, const slashvibe_mic_exchange_context_t *ctx)
{
    s_new_stream = false;
    if (s_command.cdc != ctx->connection_generation || !sv_ctl1_mode_current()) {
        return "unavailable";
    }
    if (sv_ctl1_mode_pending()) {
        return "busy";
    }
    if (action != SV_AC710_AUX_IMU_OPEN_STREAM || !s_command.display || snapshot().imu) {
        return NULL;
    }
    /* OPEN returns the warmup state, not the previous enable flag. A
     * borrowed stream must survive mode exit, including during warmup. */
    int stream = read_value(ctx, SV_AC710_AUX_IMU_GET_STREAM);
    if (starting_or_running(stream)) {
        return NULL;
    }
    if (stream != 0x10) {
        return stream < 0 ? "unavailable" : "device_failed";
    }
    int calibration = read_value(ctx, SV_AC710_AUX_IMU_GET_CALIBRATION);
    if (!calibration_idle(calibration)) {
        return calibration < 0 ? "unavailable" : "busy";
    }
    s_new_stream = true;
    return NULL;
}

void sv_ctl1_mode_finish(uint8_t action, uint8_t arg, uint16_t value)
{
    owner_t owner = snapshot();
    /* Keep the scope captured before the exchange even if exit raced its
     * successful reply. The next reader poll can then retire that scope. */
    switch (action) {
    case SV_AC710_AUX_IMU_OPEN_STREAM:
        owner.retired = false;
        owner.imu |= s_new_stream;
        break;
    case SV_AC710_AUX_IMU_GET_STREAM:
        if (value != 0x10 && value != 0x13) {
            return;
        }
        /* fall through */
    case SV_AC710_AUX_IMU_CLOSE_STREAM:
        owner.imu = false;
        owner.retired = false;
        break;
    case SV_AC710_AUX_HAPTIC_PLAY:
    case SV_AC710_AUX_HAPTIC_PLAY_CUSTOM:
        owner.motor = s_command.display != 0;
        break;
    case SV_AC710_AUX_HAPTIC_GET_STATE:
        if (starting_or_running(value)) {
            return;
        }
        owner.motor = false;
        break;
    case SV_AC710_AUX_HAPTIC_ENABLE:
        if (arg != 0) {
            return;
        }
        /* fall through */
    case SV_AC710_AUX_HAPTIC_STOP:
        owner.motor = false;
        break;
    default:
        return;
    }
    owner.scope = s_command;
    publish(owner, false);
}

static bool cleanup_current(uint32_t generation)
{
    return generation == s_command.cdc && sv_ctl1_mode_current();
}

void sv_ctl1_mode_cleanup(void)
{
    owner_t owner = snapshot();
    s_command = current_scope();
    if (!expired(owner)) {
        return;
    }
    /* Never issue old cleanup against another TX or a newly entered display. */
    if (owner.scope.source != s_command.source ||
        (s_command.display && owner.scope.display != s_command.display)) {
        publish((owner_t){.retired = owner.retired || owner.imu}, true);
        return;
    }
    const slashvibe_mic_exchange_context_t ctx = {
        .connection_generation = s_command.cdc,
        .deadline_ms = usb_ctl1_now_ms() + SV_CTL1_TX_BUDGET_MS,
        .is_current = cleanup_current,
    };
    if (owner.motor) {
        int state = read_value(&ctx, SV_AC710_AUX_HAPTIC_GET_STATE);
        owner.motor = state < 0;
        if (starting_or_running(state)) {
            owner.motor = read_value(&ctx, SV_AC710_AUX_HAPTIC_STOP) != 0;
        }
    }
    if (owner.imu) {
        int state = read_value(&ctx, SV_AC710_AUX_IMU_GET_STREAM);
        /* CLOSE cancels calibration. Confirm it is idle during this cleanup attempt first. */
        owner.imu = state != 0x10;
        if (starting_or_running(state) &&
            calibration_idle(read_value(&ctx, SV_AC710_AUX_IMU_GET_CALIBRATION))) {
            owner.imu = read_value(&ctx, SV_AC710_AUX_IMU_CLOSE_STREAM) != 0;
        }
    }
    if (!owner.imu && !owner.motor) {
        publish((owner_t){.retired = owner.retired}, false);
    } else if (++owner.attempts >= 4) {
        /* The stream remains fenced until a new explicit OPEN or CLOSE. */
        publish((owner_t){.retired = owner.retired || owner.imu}, true);
    } else {
        owner.last_ms = usb_ctl1_now_ms();
        publish(owner, false);
    }
}
#endif
