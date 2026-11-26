#include "slashvibe_audio_feedback_queue.h"

#include <string.h>

void sv_audio_feedback_queue_init(sv_audio_feedback_queue_t *queue)
{
    if(queue != NULL) memset(queue, 0, sizeof(*queue));
}

bool sv_audio_feedback_queue_push(sv_audio_feedback_queue_t *queue,
                                  sv_audio_feedback_item_t item)
{
    if(queue == NULL) return false;
    for(uint8_t index = 0; index < queue->count; ++index) {
        if(queue->items[index].kind == item.kind &&
           queue->items[index].identity == item.identity) {
            return true;
        }
    }
    if(queue->count < SV_AUDIO_FEEDBACK_QUEUE_CAPACITY) {
        queue->items[queue->count++] = item;
        return true;
    }
    uint8_t lowest = 0;
    for(uint8_t index = 1; index < queue->count; ++index) {
        if(queue->items[index].priority < queue->items[lowest].priority) lowest = index;
    }
    if(item.priority <= queue->items[lowest].priority) return false;
    queue->items[lowest] = item;
    return true;
}

bool sv_audio_feedback_queue_take(sv_audio_feedback_queue_t *queue,
                                  sv_audio_feedback_item_t *item)
{
    if(queue == NULL || item == NULL || queue->count == 0) return false;
    uint8_t best = 0;
    for(uint8_t index = 1; index < queue->count; ++index) {
        if(queue->items[index].priority > queue->items[best].priority) best = index;
    }
    *item = queue->items[best];
    --queue->count;
    if(best != queue->count) queue->items[best] = queue->items[queue->count];
    return true;
}
