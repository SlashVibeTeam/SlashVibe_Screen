#pragma once

#include <stdint.h>

/* Core-owned Screen metadata, never serialized into the HostLink wire protocol.
 * Entries follow the order submitted by the task pool. Status and read-only information are used for reminders. */
#define SLASHVIBE_TASK_CATALOG_CAPACITY 32U

typedef struct {
    uint64_t task_id;
    uint64_t attention_version;
    uint8_t state;
    uint8_t read_rank;
} sv_task_catalog_entry_t;

typedef struct {
    uint8_t count;
    uint8_t authority;
    uint32_t epoch;
    sv_task_catalog_entry_t entries[SLASHVIBE_TASK_CATALOG_CAPACITY];
} sv_task_catalog_t;

typedef struct {
    uint64_t task_id;
    uint64_t attention_version;
    uint8_t read_rank;
} sv_dashboard_attention_record_t;

typedef struct {
    uint8_t count;
    uint8_t authority;
    uint32_t epoch;
    sv_dashboard_attention_record_t records[SLASHVIBE_TASK_CATALOG_CAPACITY];
} sv_task_read_state_t;
