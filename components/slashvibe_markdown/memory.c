#include "markdown.h"
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <stdint.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
/* Header preserves malloc alignment. Counters describe this component only. */
typedef union { max_align_t alignment; size_t size; } allocation_t;
static atomic_size_t live, peak, allocations;
void *sv_md_alloc(size_t size) {
    if(size == 0 || size > SV_MD_MEMORY_BUDGET - sizeof(allocation_t)) return NULL;
    size_t total = size + sizeof(allocation_t), previous = atomic_load(&live);
    do { if(previous > SV_MD_MEMORY_BUDGET - total) return NULL; }
    while(!atomic_compare_exchange_weak(&live, &previous, previous + total));
#ifdef ESP_PLATFORM
    allocation_t *p = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    allocation_t *p = malloc(total);
#endif
    if(!p) { atomic_fetch_sub(&live,total); return NULL; }
    p->size = size; atomic_fetch_add(&allocations,1);
    size_t high=atomic_load(&peak);
    while(high < previous+total && !atomic_compare_exchange_weak(&peak,&high,previous+total)) {}
    return p+1;
}
void sv_md_free(void *pointer) {
    if(!pointer) return;
    allocation_t *p=(allocation_t*)pointer-1;
    atomic_fetch_sub(&live,p->size+sizeof(*p)); free(p);
}
void *sv_md_realloc(void *pointer,size_t size) {
    if(!pointer) return sv_md_alloc(size);
    if(!size) { sv_md_free(pointer); return NULL; }
    allocation_t *old=(allocation_t*)pointer-1;
    void *next=sv_md_alloc(size); if(!next) return NULL;
    memcpy(next,pointer,old->size<size?old->size:size); sv_md_free(pointer); return next;
}
sv_md_memory_t sv_md_memory(void) {
    return (sv_md_memory_t){atomic_load(&live),atomic_load(&peak),atomic_load(&allocations)};
}
