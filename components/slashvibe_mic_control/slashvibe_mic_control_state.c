#include "slashvibe_mic_control_state.h"

#include <string.h>

bool slashvibe_mic_control_event_is_valid(const sv_input_event_t *event)
{
    return sv_input_event_is_valid(event) && event->source_sequence <= UINT8_MAX;
}

void slashvibe_mic_input_state_init(slashvibe_mic_input_state_t *state)
{
    if (state != NULL) memset(state, 0, sizeof(*state));
}

static void fill_event(sv_input_event_t *event,
                       uint8_t wireless_sequence,
                       uint32_t connection_epoch,
                       uint32_t now_ms,
                       uint8_t kind,
                       uint8_t element_id,
                       uint8_t phase,
                       int32_t value)
{
    memset(event, 0, sizeof(*event));
    event->source_device_id[0] = 1u;
    event->source_sequence = wireless_sequence;
    event->connection_epoch = connection_epoch;
    event->kind = kind;
    event->element_id = element_id;
    event->phase = phase;
    event->presence_flags = SV_INPUT_HAS_EVENT_TIME;
    event->value = value;
    event->event_time_ms = now_ms;
}

bool slashvibe_mic_input_state_apply(
    slashvibe_mic_input_state_t *state,
    const slashvibe_mic_control_packet_t *packet,
    uint32_t connection_epoch,
    uint32_t now_ms,
    sv_input_event_t *event)
{
    if (state == NULL || packet == NULL || event == NULL ||
        connection_epoch == 0u || packet->type != SLASHVIBE_MIC_PACKET_CONTROL) {
        return false;
    }
    if (packet->id == SLASHVIBE_MIC_CONTROL_ID_JOYSTICK_DIRECTION) {
        if (state->direction == packet->value) return false;
        state->direction = packet->value;
        fill_event(event, packet->wireless_sequence, connection_epoch, now_ms,
                   SV_INPUT_KIND_JOYSTICK, SV_INPUT_ELEMENT_DIRECTION,
                   SV_INPUT_PHASE_DIRECTION, packet->value);
        return true;
    }

    uint8_t mask;
    if (packet->id == SLASHVIBE_MIC_CONTROL_ID_JOYSTICK_BUTTON) {
        mask = SLASHVIBE_MIC_ACTIVE_JOYSTICK_BUTTON;
    } else if (packet->id >= SLASHVIBE_MIC_CONTROL_ID_KEY1 &&
               packet->id <= SLASHVIBE_MIC_CONTROL_ID_KEY3) {
        mask = (uint8_t)(1u << (packet->id - SLASHVIBE_MIC_CONTROL_ID_KEY1));
    } else {
        /* Legacy held notifications contain no new physical edge. */
        return false;
    }

    const bool pressed = packet->value != 0u;
    if (((state->keys & mask) != 0u) == pressed) return false;
    if (pressed) state->keys |= mask;
    else state->keys &= (uint8_t)~mask;
    fill_event(event, packet->wireless_sequence, connection_epoch, now_ms,
               SV_INPUT_KIND_BUTTON, packet->id,
               pressed ? SV_INPUT_PHASE_DOWN : SV_INPUT_PHASE_UP, packet->value);
    return true;
}

bool slashvibe_mic_input_state_update(slashvibe_mic_input_state_t *state,
    const slashvibe_mic_control_packet_t *packet, uint32_t epoch, uint32_t now_ms,
    sv_input_physical_state_t *sample, sv_input_event_t events[5], unsigned *count)
{
    if(!state || !packet || !epoch || !sample || !events || !count ||
       packet->type != SLASHVIBE_MIC_PACKET_CONTROL) return false;
    *count = 0;
    uint8_t before = state->keys, old_direction = state->direction;
    bool full = packet->id == SLASHVIBE_MIC_CONTROL_ID_ACTIVE_STATE;
    if(full) {
        uint8_t direction = packet->value >> SLASHVIBE_MIC_ACTIVE_DIRECTION_SHIFT;
        if(direction > SV_INPUT_JOYSTICK_DOWN) return false;
        state->keys = packet->value & 15u;
        state->direction = direction;
    } else if(!slashvibe_mic_input_state_apply(state, packet, epoch, now_ms, events)) {
        return false;
    }

    *sample = (sv_input_physical_state_t){.kind = SV_INPUT_CHANGE, .epoch = epoch, .time_ms = now_ms,
                                 .keys = state->keys, .direction = state->direction};
    if(!state->known && full) {
        state->known = true;
        state->baseline_keys = state->keys;
        state->baseline_direction = state->direction != SV_INPUT_JOYSTICK_CENTER;
        sample->kind = SV_INPUT_BASELINE;
        return true;
    }
    state->known = true;
    if(before == state->keys && old_direction == state->direction) return false;
    sample->pressed = state->keys & ~before;
    uint8_t changes = (before ^ state->keys) & ~state->baseline_keys;
    state->baseline_keys &= state->keys;
    for(unsigned key = 0; key < 4; ++key) {
        uint8_t bit = 1u << key;
        if(!(changes & bit)) continue;
        bool down = (state->keys & bit) != 0;
        fill_event(&events[(*count)++], packet->wireless_sequence, epoch, now_ms,
                   SV_INPUT_KIND_BUTTON, key == 3 ? SV_INPUT_ELEMENT_KEY4 : SV_INPUT_ELEMENT_KEY1 + key,
                   down ? SV_INPUT_PHASE_DOWN : SV_INPUT_PHASE_UP, down);
    }
    if(old_direction != state->direction && !state->baseline_direction) {
        fill_event(&events[(*count)++], packet->wireless_sequence, epoch, now_ms,
                   SV_INPUT_KIND_JOYSTICK, SV_INPUT_ELEMENT_DIRECTION, SV_INPUT_PHASE_DIRECTION,
                   state->direction);
    }
    if(!state->direction) state->baseline_direction = false;
    return true;
}

void slashvibe_mic_audio_binding_reset(slashvibe_mic_audio_binding_t *binding)
{
    if (binding != NULL) memset(binding, 0, sizeof(*binding));
}

bool slashvibe_mic_audio_binding_accept(slashvibe_mic_audio_binding_t *binding,
                                        uint32_t connection_epoch,
                                        uint32_t route_revision,
                                        uint32_t route_generation)
{
    if (binding == NULL || connection_epoch == 0u || route_generation == 0u) {
        return false;
    }
    if (!binding->locked) {
        binding->locked = true;
        binding->connection_epoch = connection_epoch;
        binding->route_revision = route_revision;
        binding->route_generation = route_generation;
        return true;
    }
    return slashvibe_mic_audio_binding_matches(binding, connection_epoch,
                                               route_revision, route_generation);
}

bool slashvibe_mic_audio_binding_matches(
    const slashvibe_mic_audio_binding_t *binding,
    uint32_t connection_epoch,
    uint32_t route_revision,
    uint32_t route_generation)
{
    return binding != NULL && binding->locked &&
           binding->connection_epoch == connection_epoch &&
           binding->route_revision == route_revision &&
           binding->route_generation == route_generation;
}

size_t slashvibe_mic_uac_packet_samples(size_t buffered_mono_samples)
{
    if (buffered_mono_samples < 64u) return 31u;
    if (buffered_mono_samples > 384u) return 33u;
    return 32u;
}
