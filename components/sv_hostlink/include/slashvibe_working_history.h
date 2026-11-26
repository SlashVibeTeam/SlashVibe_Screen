#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_WORKING_MESSAGE_COUNT_MAX 8U
#define SLASHVIBE_WORKING_MESSAGE_TEXT_MAX 511U
#define SLASHVIBE_PROMPT_HISTORY_COUNT_MAX 5U
#define SLASHVIBE_WORKING_ITEM_COUNT_MAX 3U
#define SLASHVIBE_WORKING_ITEM_TEXT_MAX 192U

typedef struct {
    uint8_t count;
    char messages[SLASHVIBE_WORKING_MESSAGE_COUNT_MAX]
                 [SLASHVIBE_WORKING_MESSAGE_TEXT_MAX + 1U];
} slashvibe_working_history_t;

/* Operation 6 uses this semantic name when Working Items capability is active.
   The legacy storage shape stays binary-identical for old Mac compatibility. */
typedef slashvibe_working_history_t slashvibe_prompt_history_t;

typedef enum {
    SLASHVIBE_WORKING_ITEM_PLAN = 1,
    SLASHVIBE_WORKING_ITEM_TOOL = 2,
    SLASHVIBE_WORKING_ITEM_PROGRESS = 3,
} slashvibe_working_item_kind_t;

typedef enum {
    SLASHVIBE_WORKING_ITEM_NEUTRAL = 0,
    SLASHVIBE_WORKING_ITEM_PENDING = 1,
    SLASHVIBE_WORKING_ITEM_ACTIVE = 2,
    SLASHVIBE_WORKING_ITEM_COMPLETED = 3,
    SLASHVIBE_WORKING_ITEM_FAILED = 4,
} slashvibe_working_item_state_t;

typedef struct {
    slashvibe_working_item_kind_t kind;
    slashvibe_working_item_state_t state;
    char text[SLASHVIBE_WORKING_ITEM_TEXT_MAX + 1U];
} slashvibe_working_item_t;

typedef struct {
    uint8_t count;
    slashvibe_working_item_t items[SLASHVIBE_WORKING_ITEM_COUNT_MAX];
} slashvibe_working_items_t;

#ifdef __cplusplus
}
#endif
