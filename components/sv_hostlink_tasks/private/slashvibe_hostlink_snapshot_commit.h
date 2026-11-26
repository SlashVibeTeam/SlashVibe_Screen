#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*stage_projection)(void *ctx);
    bool (*confirm)(uint64_t snapshot_sequence, uint32_t now_ms, void *ctx);
    void (*abort_pending)(uint64_t snapshot_sequence, void *ctx);
    void (*confirm_projection)(void *ctx);
    void (*abort_projection)(void *ctx);
} slashvibe_hostlink_snapshot_commit_ops_t;

static inline bool slashvibe_hostlink_snapshot_commit_execute(
    const slashvibe_hostlink_snapshot_commit_ops_t *ops,
    uint64_t snapshot_sequence,
    uint32_t now_ms,
    void *ctx)
{
    if(ops == NULL || ops->stage_projection == NULL || ops->confirm == NULL ||
       ops->abort_pending == NULL || ops->confirm_projection == NULL ||
       ops->abort_projection == NULL) {
        return false;
    }
    if(!ops->stage_projection(ctx)) {
        ops->abort_pending(snapshot_sequence, ctx);
        return false;
    }
    if(!ops->confirm(snapshot_sequence, now_ms, ctx)) {
        ops->abort_projection(ctx);
        ops->abort_pending(snapshot_sequence, ctx);
        return false;
    }
    ops->confirm_projection(ctx);
    return true;
}

#ifdef __cplusplus
}
#endif
