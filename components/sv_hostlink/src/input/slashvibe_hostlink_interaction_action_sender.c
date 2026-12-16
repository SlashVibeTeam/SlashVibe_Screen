#include "slashvibe_hostlink_interaction_action.h"

#include <stdatomic.h>

#include "slashvibe_hostlink_device_info.h"

static atomic_uint_fast16_t s_host_features;
static atomic_uint_fast32_t s_device_features;

void slashvibe_hostlink_interaction_action_reset_sequence(void)
{
    atomic_store_explicit(&s_host_features, 0U, memory_order_release);
    atomic_store_explicit(&s_device_features, 0U, memory_order_release);
    slashvibe_hostlink_interaction_action_transport_reset();
}

void slashvibe_hostlink_interaction_action_set_host_features(uint16_t flags)
{
    atomic_store_explicit(&s_host_features, flags, memory_order_release);
}

void slashvibe_hostlink_interaction_action_set_device_features(uint32_t flags)
{
    atomic_store_explicit(&s_device_features, flags, memory_order_release);
}

bool slashvibe_hostlink_interaction_action_is_enabled(
    slashvibe_interaction_action_kind_t action)
{
    const uint16_t flags = (uint16_t)atomic_load_explicit(
        &s_host_features, memory_order_acquire);
    const uint32_t device_flags = (uint32_t)atomic_load_explicit(
        &s_device_features, memory_order_acquire);
    switch(action) {
    case SLASHVIBE_INTERACTION_ACTION_PREVIOUS_QUESTION:
    case SLASHVIBE_INTERACTION_ACTION_SKIP_QUESTION:
    case SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION:
        return (flags & SLASHVIBE_HOSTLINK_HOST_FEATURE_SEMANTIC_ACTIONS) != 0U &&
               (device_flags & SLASHVIBE_HOSTLINK_FEATURE_SEMANTIC_ACTIONS) != 0U;
    case SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION:
        return (flags &
                SLASHVIBE_HOSTLINK_HOST_FEATURE_OPEN_HOST_SESSION_ACTION) != 0U &&
               (device_flags & SLASHVIBE_HOSTLINK_FEATURE_OPEN_HOST_SESSION_ACTION) != 0U;
    case SLASHVIBE_INTERACTION_ACTION_RETURN_HOST_SESSION:
        return (flags &
                SLASHVIBE_HOSTLINK_HOST_FEATURE_RETURN_HOST_SESSION_ACTION) != 0U &&
               (device_flags &
                SLASHVIBE_HOSTLINK_FEATURE_RETURN_HOST_SESSION_ACTION) != 0U;
    default:
        return false;
    }
}

bool slashvibe_hostlink_send_interaction_action(
    const slashvibe_hostlink_interaction_action_t *action)
{
    uint8_t payload[SLASHVIBE_HOSTLINK_INTERACTION_ACTION_PAYLOAD_SIZE];
    if(!action || !slashvibe_hostlink_interaction_action_is_enabled(action->action)) return false;
    size_t size = slashvibe_hostlink_interaction_action_encode_payload(action, payload, sizeof(payload));
    return size && slashvibe_hostlink_interaction_action_transport_admit(payload, size);
}
