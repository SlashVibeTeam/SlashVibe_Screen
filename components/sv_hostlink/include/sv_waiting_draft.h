#pragma once
#include <stdint.h>

typedef struct {
    uint32_t dictation_round;
    uint8_t choices;
    char text[1025];
} sv_waiting_draft_t;
