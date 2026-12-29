#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Maintenance publishes by value without blocking. A zero BEGIN generation binds no page. */
#ifdef SLASHVIBE_OTA_UI
uint32_t sv_ota_display_begin(uint8_t target, size_t expected, uint32_t revision);
void sv_ota_display_progress(uint32_t id, size_t written);
void sv_ota_display_verifying(uint32_t id);
void sv_ota_display_query(uint32_t id, uint32_t running_revision, bool end_sent);
#else
static inline uint32_t sv_ota_display_begin(uint8_t target, size_t expected, uint32_t revision)
{
    (void)target;
    (void)expected;
    (void)revision;
    return 0;
}
static inline void sv_ota_display_progress(uint32_t id, size_t written)
{
    (void)id;
    (void)written;
}
static inline void sv_ota_display_verifying(uint32_t id)
{
    (void)id;
}
static inline void sv_ota_display_query(uint32_t id, uint32_t running_revision, bool end_sent)
{
    (void)id;
    (void)running_revision;
    (void)end_sent;
}
#endif
