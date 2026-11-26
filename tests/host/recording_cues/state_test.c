#include <assert.h>
#include "recording_state.h"

int main(void)
{
    sv_recording_state_t state = {0};
    uint8_t frame[] = {0x2A, 1, 2, 42, 0, 0, 0};
    uint32_t round;
    bool started;
    assert(!sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
    frame[2] = 1;
    assert(!sv_recording_accept(&state, frame, sizeof(frame)-1, &round, &started));
    assert(sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
    assert(round == 42 && started);
    assert(!sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
    frame[2] = 2;
    assert(sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
    assert(round == 42 && !started);
    assert(!sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
    frame[2] = 1;
    frame[3] = 41;
    assert(!sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
    frame[3] = 43;
    assert(sv_recording_accept(&state, frame, sizeof(frame), &round, &started));
}
