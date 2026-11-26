#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sv_sound_feedback_types.h"

enum { SV_AUDIO_FEEDBACK_QUEUE_CAPACITY = 4 };

typedef enum {
    SV_AUDIO_FEEDBACK_ITEM_DIAGNOSTIC,
    SV_AUDIO_FEEDBACK_ITEM_SEMANTIC,
} sv_audio_feedback_item_kind_t;

typedef struct {
    uint8_t identity;
    uint8_t priority;
    sv_audio_feedback_item_kind_t kind;
} sv_audio_feedback_item_t;

typedef struct {
    sv_audio_feedback_item_t items[SV_AUDIO_FEEDBACK_QUEUE_CAPACITY];
    uint8_t count;
} sv_audio_feedback_queue_t;

void sv_audio_feedback_queue_init(sv_audio_feedback_queue_t *queue);
bool sv_audio_feedback_queue_push(sv_audio_feedback_queue_t *queue,
                                  sv_audio_feedback_item_t item);
bool sv_audio_feedback_queue_take(sv_audio_feedback_queue_t *queue,
                                  sv_audio_feedback_item_t *item);
