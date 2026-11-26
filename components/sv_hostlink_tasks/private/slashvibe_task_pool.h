#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sv_host_task_record.h"
#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_TASK_POOL_MAX_CAPACITY 32U
#define SLASHVIBE_TASK_POOL_INDEX_CAPACITY 64U
#define SLASHVIBE_TASK_POOL_MAX_OPERATIONS 64U

typedef enum {
    SV_TASK_POOL_TXN_FULL = 1,
    SV_TASK_POOL_TXN_DELTA = 2,
} sv_task_pool_transaction_kind_t;

typedef enum {
    SV_TASK_POOL_OP_UPSERT = 1,
    SV_TASK_POOL_OP_REMOVE = 2,
} sv_task_pool_operation_kind_t;

typedef enum {
    SV_TASK_POOL_APPLY_OK = 0,
    SV_TASK_POOL_APPLY_DUPLICATE,
    SV_TASK_POOL_APPLY_INVALID_ARGUMENT,
    SV_TASK_POOL_APPLY_NO_BASELINE,
    SV_TASK_POOL_APPLY_EPOCH_MISMATCH,
    SV_TASK_POOL_APPLY_REVISION_GAP,
    SV_TASK_POOL_APPLY_REVISION_CONFLICT,
    SV_TASK_POOL_APPLY_DIGEST_MISMATCH,
    SV_TASK_POOL_APPLY_CAPACITY_EXCEEDED,
    SV_TASK_POOL_APPLY_INVALID_OPERATION,
    SV_TASK_POOL_APPLY_INVALID_ORDER,
    SV_TASK_POOL_APPLY_INVALID_SELECTION,
} sv_task_pool_apply_status_t;

typedef struct {
    sv_task_pool_operation_kind_t kind;
    uint64_t task_id;
    uint32_t task_revision;
    sv_host_task_t task;
    slashvibe_working_history_t working_history;
    slashvibe_working_items_t working_items;
} sv_task_pool_operation_t;

typedef struct {
    uint16_t board_flags;
    uint16_t hidden_count;
    uint16_t token_flags;
    uint16_t token_metric_count;
} sv_task_pool_board_meta_t;

typedef struct {
    sv_task_pool_transaction_kind_t kind;
    uint8_t authority;
    uint32_t epoch;
    uint32_t base_revision;
    uint32_t global_revision;
    uint32_t result_digest;
    bool field_delta_format;
    uint16_t result_task_count;
    const sv_task_pool_operation_t *operations;
    uint16_t operation_count;
    const uint64_t *order;
    uint16_t order_count;
    bool has_order;
    uint64_t selected_task_id;
    bool has_selection;
    sv_task_pool_board_meta_t board_meta;
    bool has_board_meta;
    uint16_t token_flags;
    const slashvibe_token_metric_t *token_metrics;
    uint8_t token_metric_count;
    uint8_t token_selected_index;
    bool has_token_metrics;
} sv_task_pool_transaction_t;

typedef struct {
    uint8_t slot;
    uint32_t generation;
    uint64_t task_id;
} sv_task_pool_handle_t;

typedef struct {
    bool occupied;
    uint32_t generation;
    uint32_t task_revision;
    sv_host_task_t task;
    slashvibe_working_history_t working_history;
    slashvibe_working_items_t working_items;
    uint64_t attention_version;
} sv_task_pool_slot_t;

typedef struct {
    sv_task_pool_slot_t *slots;
    uint8_t capacity;
    uint8_t count;
    uint64_t order[SLASHVIBE_TASK_POOL_MAX_CAPACITY];
    uint64_t selected_task_id;
    uint64_t focused_task_id;
    uint64_t projection_start_task_id;
    bool projection_anchor_active;
    uint8_t projection_anchor_authority;
    uint32_t projection_anchor_epoch;
    uint64_t index_keys[SLASHVIBE_TASK_POOL_INDEX_CAPACITY];
    uint8_t index_slots[SLASHVIBE_TASK_POOL_INDEX_CAPACITY];
    uint8_t authority;
    uint32_t epoch;
    uint32_t revision;
    uint32_t digest;
    sv_task_pool_board_meta_t board_meta;
    uint16_t token_flags;
    slashvibe_token_metric_t token_metrics[SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS];
    uint8_t token_metric_count;
    uint8_t token_selected_index;
    bool has_token_metrics;
    bool has_baseline;
    bool stale;
    uint64_t attention_sequence;
    sv_task_read_state_t reading;
    bool connection_baseline_pending;
} sv_task_pool_t;

typedef struct {
    uint64_t task_id;
    uint64_t start_task_id;
    bool active;
    uint8_t authority;
    uint32_t epoch;
} sv_task_pool_projection_anchor_t;

bool sv_task_pool_init(sv_task_pool_t *pool, uint8_t capacity);
void sv_task_pool_deinit(sv_task_pool_t *pool);
void sv_task_pool_reset(sv_task_pool_t *pool);
void sv_task_pool_begin_connection(sv_task_pool_t *pool);
bool sv_task_pool_copy_state(sv_task_pool_t *destination,
                             const sv_task_pool_t *source);
void sv_task_pool_mark_stale(sv_task_pool_t *pool, bool stale);

sv_task_pool_apply_status_t sv_task_pool_apply_checked(
    sv_task_pool_t *pool, const sv_task_pool_transaction_t *transaction,
    uint32_t *computed_digest);
sv_task_pool_apply_status_t sv_task_pool_apply(
    sv_task_pool_t *pool,
    const sv_task_pool_transaction_t *transaction);
uint32_t sv_task_pool_result_digest(const sv_task_pool_t *pool,
                                    const sv_task_pool_transaction_t *transaction,
                                    sv_task_pool_apply_status_t *out_status);

bool sv_task_pool_find(const sv_task_pool_t *pool,
                       uint64_t task_id,
                       sv_task_pool_handle_t *out_handle);
bool sv_task_pool_handle_at(const sv_task_pool_t *pool,
                            uint8_t order_index,
                            sv_task_pool_handle_t *out_handle);
bool sv_task_pool_copy_task(const sv_task_pool_t *pool,
                            sv_task_pool_handle_t handle,
                            sv_host_task_t *out_task);
uint8_t sv_task_pool_projection_start(const sv_task_pool_t *pool);
bool sv_task_pool_set_focus(sv_task_pool_t *pool, uint64_t task_id);
void sv_task_pool_invalidate_projection_anchor(sv_task_pool_t *pool);
void sv_task_pool_capture_projection_anchor(
    const sv_task_pool_t *pool,
    sv_task_pool_projection_anchor_t *out_anchor);
bool sv_task_pool_restore_projection_anchor(
    sv_task_pool_t *pool,
    const sv_task_pool_projection_anchor_t *anchor);
int16_t sv_task_pool_order_index(const sv_task_pool_t *pool, uint64_t task_id);


void sv_task_pool_catalog(const sv_task_pool_t *pool, sv_task_catalog_t *out);
uint8_t sv_task_pool_projection_order(const sv_task_pool_t *pool, uint64_t *order);

#ifdef __cplusplus
}
#endif
