#include "slashvibe_mic_control_runtime.h"

#include <stdatomic.h>

static _Atomic(slashvibe_mic_control_input_gate_t) s_input_gate;
static void *s_input_gate_context;

void slashvibe_mic_control_set_input_gate(slashvibe_mic_control_input_gate_t gate, void *context)
{
    s_input_gate_context = context;
    atomic_store_explicit(&s_input_gate, gate, memory_order_release);
}

bool slashvibe_mic_control_input_allowed(const sv_input_event_t *event)
{
    slashvibe_mic_control_input_gate_t gate = atomic_load_explicit(&s_input_gate, memory_order_acquire);
    return gate == NULL || gate(event, s_input_gate_context);
}
