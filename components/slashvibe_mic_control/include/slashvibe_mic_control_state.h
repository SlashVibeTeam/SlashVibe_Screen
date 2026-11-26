#ifndef SLASHVIBE_MIC_CONTROL_STATE_H
#define SLASHVIBE_MIC_CONTROL_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_mic_control_wire.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "sv_input_event.h"

typedef struct {
    bool known;
    uint8_t baseline_keys;
    bool baseline_direction;
    uint8_t keys;
    uint8_t direction;
} slashvibe_mic_input_state_t;

typedef struct {
    bool locked;
    uint32_t connection_epoch;
    uint32_t route_revision;
    uint32_t route_generation;
} slashvibe_mic_audio_binding_t;

bool slashvibe_mic_control_event_is_valid(
    const sv_input_event_t *event);
void slashvibe_mic_input_state_init(slashvibe_mic_input_state_t *state);
bool slashvibe_mic_input_state_apply(
    slashvibe_mic_input_state_t *state,
    const slashvibe_mic_control_packet_t *packet,
    uint32_t connection_epoch,
    uint32_t now_ms,
    sv_input_event_t *event);
/* The UART owner delivers the sample before dispatching its local UI edges. */
bool slashvibe_mic_input_state_update(slashvibe_mic_input_state_t *state,
    const slashvibe_mic_control_packet_t *packet, uint32_t epoch, uint32_t now_ms,
    sv_input_physical_state_t *sample, sv_input_event_t events[5], unsigned *count);
void slashvibe_mic_audio_binding_reset(slashvibe_mic_audio_binding_t *binding);
bool slashvibe_mic_audio_binding_accept(slashvibe_mic_audio_binding_t *binding,
                                        uint32_t connection_epoch,
                                        uint32_t route_revision,
                                        uint32_t route_generation);
bool slashvibe_mic_audio_binding_matches(
    const slashvibe_mic_audio_binding_t *binding,
    uint32_t connection_epoch,
    uint32_t route_revision,
    uint32_t route_generation);
size_t slashvibe_mic_uac_packet_samples(size_t buffered_mono_samples);

#ifdef __cplusplus
}
#endif

#endif
