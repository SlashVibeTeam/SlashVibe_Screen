#pragma once
#include "sv_sound_feedback.h"
#include "slashvibe_audio_feedback_queue.h"
#include <stdatomic.h>

#define AUDIO_DIAG_SAMPLE_RATE 22050
#define AUDIO_DIAG_CHANNELS 2
#define AUDIO_DIAG_AMPLITUDE 4200
#define AUDIO_DIAG_CHUNK_FRAMES 192
#define AUDIO_DIAG_ENABLE CONFIG_SLASHVIBE_AUDIO_DIAG_ENABLE
/* ESP-IDF's xTaskCreateStatic depth is measured in bytes on this target. */
#define AUDIO_DIAG_ASYNC_TASK_STACK_BYTES 4096U


extern atomic_bool sv_sound_effects_enabled;
extern atomic_bool sv_sound_startup_enabled;
extern _Atomic(board_audio_diag_startup_preset_t) sv_sound_startup_preset;
uint8_t audio_feedback_priority(board_audio_diag_code_t code);
board_audio_diag_code_t audio_feedback_item_code(const sv_audio_feedback_item_t *item);
/* The player owns the backend mutex while running tone synthesis. */
bool audio_diag_should_abort(void);
esp_err_t board_audio_diag_start(void);
esp_err_t audio_diag_write_samples(const int16_t *samples, size_t bytes);
void audio_diag_speaker_finish(bool abort);
void board_audio_diag_play_locked(board_audio_diag_code_t code);
