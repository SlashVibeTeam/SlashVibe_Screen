#include "sdkconfig.h"
#include "ctl1_tx_commands.h"

#if SV_CTL1_TX_CONTROL_ENABLED
#include "ctl1_streaming_session.h"
#include "hostlink/ctl1_cdc.h"
#include "usb_cdc_runtime.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>

/* Ownership lives only on the one control worker. The CDC reader can observe
 * one coherent snapshot, including during disconnect. No lock crosses I/O. */
typedef struct {
    uint32_t cdc, display, source;
} session_scope_t;

typedef struct {
    session_scope_t scope;
    /* Cleanup can still be due when the current resource state is uncertain. */
    bool imu_cleanup_required;
    bool haptic_cleanup_required;
    bool imu_delivery_fenced;
    unsigned cleanup_attempts;
    uint32_t last_cleanup_ms;
} resource_owner_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static resource_owner_t s_owner;
static uint32_t s_cleanup_failures;
static session_scope_t s_command_scope;
/* One command at a time. The reader can time out while the worker still checks TX. */
typedef enum { OPEN_UNCLASSIFIED, OPEN_EXISTING, OPEN_FROM_CLOSED } open_origin_t;
static _Atomic(open_origin_t) s_open_origin;
/* CDC reader only. Keep the request ID until a successful reply is sent so that
 * a retry with the same ID can replay the cached result. */
typedef struct {
    enum { OPEN_NONE, OPEN_WAITING_ACK, OPEN_CONFIRMED, OPEN_UNCERTAIN } state;
    uint32_t pending_reply_id;
} imu_delivery_t;
static imu_delivery_t s_imu_delivery;

static session_scope_t capture_scope(uint32_t generation)
{
    const usb_ctl1_platform_t *platform = usb_ctl1_platform();
    uint32_t display = platform->streaming_session ? platform->streaming_session() : 0;
    return (session_scope_t){generation, display, sv_mic_tx_source_generation()};
}

void sv_ctl1_streaming_bind_command(uint32_t generation)
{
    s_command_scope = capture_scope(generation);
    atomic_store(&s_open_origin, OPEN_UNCLASSIFIED);
}

void sv_ctl1_streaming_reset_imu_delivery(void)
{
    s_imu_delivery = (imu_delivery_t){.state = OPEN_NONE};
}

void sv_ctl1_streaming_note_open_result(uint32_t id, bool uncertain)
{
    if (s_imu_delivery.state == OPEN_CONFIRMED &&
        atomic_load(&s_open_origin) == OPEN_EXISTING) {
        return;
    }
    s_imu_delivery = (imu_delivery_t){
        .state = uncertain ? OPEN_UNCERTAIN : OPEN_WAITING_ACK,
        .pending_reply_id = uncertain ? 0 : id,
    };
}

bool sv_ctl1_streaming_open_ack_sent(const char *wire, size_t length)
{
    if (s_imu_delivery.state != OPEN_WAITING_ACK) {
        return false;
    }
    sv_ctl1_value_t root = {wire, length};
    uint32_t id;
    if (sv_ctl1_json_uint(sv_ctl1_json_member(root, "id"), &id) &&
        id == s_imu_delivery.pending_reply_id &&
        sv_ctl1_json_member(root, "ok").size) {
        s_imu_delivery = (imu_delivery_t){.state = OPEN_CONFIRMED};
        return true;
    }
    return false;
}

static session_scope_t current_scope(void)
{
    return capture_scope(usb_cdc_runtime_connection_generation());
}

static bool same_scope(session_scope_t a, session_scope_t b)
{
    return a.cdc == b.cdc && a.display == b.display && a.source == b.source;
}

static resource_owner_t owner_snapshot(void)
{
    taskENTER_CRITICAL(&s_lock);
    resource_owner_t owner = s_owner;
    taskEXIT_CRITICAL(&s_lock);
    return owner;
}

static void publish_owner(resource_owner_t owner, bool failed)
{
    taskENTER_CRITICAL(&s_lock);
    s_owner = owner;
    if (failed) {
        ++s_cleanup_failures;
    }
    taskEXIT_CRITICAL(&s_lock);
}

uint32_t sv_ctl1_streaming_cleanup_failures(void)
{
    taskENTER_CRITICAL(&s_lock);
    uint32_t count = s_cleanup_failures;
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

static bool needs_cleanup(resource_owner_t owner)
{
    return owner.imu_cleanup_required || owner.haptic_cleanup_required;
}

/* The reader uses the live scope. The worker takes one snapshot per operation. */
static bool ownership_expired(resource_owner_t owner, const session_scope_t *scope)
{
    return needs_cleanup(owner) && !same_scope(owner.scope, scope ? *scope : current_scope());
}

bool sv_ctl1_streaming_cleanup_pending(void)
{
    return ownership_expired(owner_snapshot(), NULL);
}

bool sv_ctl1_streaming_cleanup_due(void)
{
    resource_owner_t owner = owner_snapshot();
    return ownership_expired(owner, NULL) &&
           (!owner.cleanup_attempts || usb_ctl1_now_ms() - owner.last_cleanup_ms >= 500);
}

bool sv_ctl1_streaming_imu_blocked(void)
{
    if (s_imu_delivery.state == OPEN_WAITING_ACK || s_imu_delivery.state == OPEN_UNCERTAIN) {
        return true;
    }
    resource_owner_t owner = owner_snapshot();
    return owner.imu_delivery_fenced ||
           (owner.imu_cleanup_required && !same_scope(owner.scope, current_scope()));
}

bool sv_ctl1_streaming_command_current(void)
{
    return same_scope(s_command_scope, current_scope());
}

static int exchange_tx_command(const slashvibe_mic_exchange_context_t *ctx, uint8_t op)
{
    sv_mic_tx_reply_t reply;
    bool issued = false;
    if (sv_mic_tx_exchange(op, 0, ctx, &reply, &issued) != ESP_OK || reply.error) {
        return -1;
    }
    return reply.value;
}

static const char *probe_new_stream(const slashvibe_mic_exchange_context_t *ctx)
{
    /* OPEN returns the warmup state, not the previous enable flag. A
     * borrowed stream must survive mode exit, including during warmup. */
    int stream = exchange_tx_command(ctx, SV_AC710_AUX_IMU_GET_STREAM);
    if (starting_or_running(stream)) {
        return NULL;
    }
    if (stream != 0x10) {
        return stream < 0 ? "unavailable" : "device_failed";
    }
    int calibration = exchange_tx_command(ctx, SV_AC710_AUX_IMU_GET_CALIBRATION);
    if (!calibration_idle(calibration)) {
        return calibration < 0 ? "unavailable" : "busy";
    }
    /* TX confirmed that the previous stream closed. Its cached authorization has expired. */
    atomic_store(&s_open_origin, OPEN_FROM_CLOSED);
    return NULL;
}

const char *sv_ctl1_streaming_prepare_command(uint8_t action,
                                             const slashvibe_mic_exchange_context_t *ctx)
{
    if (s_command_scope.cdc != ctx->connection_generation ||
        !sv_ctl1_streaming_command_current()) {
        return "unavailable";
    }
    resource_owner_t owner = owner_snapshot();
    if (ownership_expired(owner, &s_command_scope)) {
        return "busy";
    }
    if (action != SV_AC710_AUX_IMU_OPEN_STREAM) {
        return NULL;
    }
    sv_mic_imu_snapshot_t prior;
    if (!owner.imu_delivery_fenced && sv_mic_imu_read(&prior) == ESP_OK && prior.streaming &&
        prior.stream_generation == s_command_scope.cdc &&
        prior.source == s_command_scope.source) {
        atomic_store(&s_open_origin, OPEN_EXISTING);
    }
    if (!s_command_scope.display || owner.imu_cleanup_required) {
        return NULL;
    }
    return probe_new_stream(ctx);
}

static void record_open_owner(bool confirmed)
{
    /* An uncertain OPEN from the closed state still needs cleanup. Keep old samples fenced. */
    bool opened_here = atomic_load(&s_open_origin) == OPEN_FROM_CLOSED;
    if (!confirmed && !opened_here) {
        return;
    }
    resource_owner_t owner = owner_snapshot();
    owner.scope = s_command_scope;
    owner.imu_cleanup_required |= opened_here;
    if (confirmed) {
        owner.imu_delivery_fenced = false;
    }
    publish_owner(owner, false);
}

void sv_ctl1_streaming_open_unknown(void)
{
    record_open_owner(false);
}

void sv_ctl1_streaming_finish_command(uint8_t action, uint8_t arg, uint16_t value)
{
    if (action == SV_AC710_AUX_IMU_OPEN_STREAM) {
        record_open_owner(true);
        return;
    }
    resource_owner_t owner = owner_snapshot();
    /* Keep the scope captured before the exchange even if exit raced its
     * successful reply. The next reader poll can then retire that scope. */
    switch (action) {
    case SV_AC710_AUX_IMU_GET_STREAM:
        if (value != 0x10 && value != 0x13) {
            return;
        }
        /* fall through */
    case SV_AC710_AUX_IMU_CLOSE_STREAM:
        owner.imu_cleanup_required = false;
        owner.imu_delivery_fenced = false;
        break;
    case SV_AC710_AUX_HAPTIC_PLAY:
    case SV_AC710_AUX_HAPTIC_PLAY_CUSTOM:
        owner.haptic_cleanup_required = s_command_scope.display != 0;
        break;
    case SV_AC710_AUX_HAPTIC_GET_STATE:
        if (starting_or_running(value)) {
            return;
        }
        owner.haptic_cleanup_required = false;
        break;
    case SV_AC710_AUX_HAPTIC_ENABLE:
        if (arg != 0) {
            return;
        }
        /* fall through */
    case SV_AC710_AUX_HAPTIC_STOP:
        owner.haptic_cleanup_required = false;
        break;
    default:
        return;
    }
    owner.scope = s_command_scope;
    publish_owner(owner, false);
}

static bool cleanup_current(uint32_t generation)
{
    return generation == s_command_scope.cdc && sv_ctl1_streaming_command_current();
}

static void retire_owner(resource_owner_t owner, bool failed)
{
    /* Fence old samples and discard the old retry budget even if cleanup failed. */
    publish_owner((resource_owner_t){
        .imu_delivery_fenced = owner.imu_delivery_fenced || owner.imu_cleanup_required,
    }, failed);
}

void sv_ctl1_streaming_cleanup(void)
{
    resource_owner_t owner = owner_snapshot();
    s_command_scope = current_scope();
    if (!ownership_expired(owner, &s_command_scope)) {
        return;
    }
    /* Never issue old cleanup against another TX or a newly entered display. */
    if (owner.scope.source != s_command_scope.source ||
        (s_command_scope.display && owner.scope.display != s_command_scope.display)) {
        retire_owner(owner, true);
        return;
    }
    const slashvibe_mic_exchange_context_t ctx = {
        .connection_generation = s_command_scope.cdc,
        .deadline_ms = usb_ctl1_now_ms() + SV_CTL1_TX_BUDGET_MS,
        .is_current = cleanup_current,
    };
    if (owner.haptic_cleanup_required) {
        int state = exchange_tx_command(&ctx, SV_AC710_AUX_HAPTIC_GET_STATE);
        owner.haptic_cleanup_required = state < 0;
        if (starting_or_running(state)) {
            owner.haptic_cleanup_required =
                exchange_tx_command(&ctx, SV_AC710_AUX_HAPTIC_STOP) != 0;
        }
    }
    if (owner.imu_cleanup_required) {
        /* A late sample from the old stream cannot regain delivery rights after CLOSE. */
        owner.imu_delivery_fenced = true;
        int state = exchange_tx_command(&ctx, SV_AC710_AUX_IMU_GET_STREAM);
        /* CLOSE cancels calibration. Confirm it is idle during this cleanup attempt first. */
        owner.imu_cleanup_required = state != 0x10;
        if (starting_or_running(state) &&
            calibration_idle(exchange_tx_command(&ctx, SV_AC710_AUX_IMU_GET_CALIBRATION))) {
            owner.imu_cleanup_required =
                exchange_tx_command(&ctx, SV_AC710_AUX_IMU_CLOSE_STREAM) != 0;
        }
    }
    if (!needs_cleanup(owner)) {
        retire_owner(owner, false);
    } else if (++owner.cleanup_attempts >= 4) {
        retire_owner(owner, true);
    } else {
        owner.last_cleanup_ms = usb_ctl1_now_ms();
        publish_owner(owner, false);
    }
}
#endif
