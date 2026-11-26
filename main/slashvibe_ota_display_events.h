#pragma once
#include <stddef.h>
#include <stdint.h>

/* Facts only: implementations publish the existing UI-task snapshot. */
#ifdef SLASHVIBE_OTA_UI
void sv_ota_display_begin(uint8_t target, size_t expected);
void sv_ota_display_progress(uint8_t target, size_t written);
void sv_ota_display_verifying(uint8_t target);
#else
static inline void sv_ota_display_begin(uint8_t target, size_t expected) { (void)target; (void)expected; }
static inline void sv_ota_display_progress(uint8_t target, size_t written) { (void)target; (void)written; }
static inline void sv_ota_display_verifying(uint8_t target) { (void)target; }
#endif
