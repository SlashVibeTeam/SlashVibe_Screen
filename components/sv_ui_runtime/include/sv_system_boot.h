#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "sv_system_boot_motion.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_SYSTEM_BOOT_NOTICE_TEXT_MAX = 64,
};

typedef struct {
    const lv_font_t *recovery_title_font;
    const lv_font_t *recovery_detail_font;
    bool reduced_motion;
} sv_system_boot_config_t;

typedef struct {
    bool recovery_notice;
    const char *recovery_title;
    const char *recovery_detail;
} sv_system_boot_presentation_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *slash;
    lv_obj_t *wordmark;
    lv_obj_t *recovery_title;
    lv_obj_t *recovery_detail;
    sv_system_boot_config_t config;
    uint32_t started_at_ms;
    uint32_t exit_requested_elapsed_ms;
    sv_system_boot_motion_frame_t frame;
    char recovery_title_text[SV_SYSTEM_BOOT_NOTICE_TEXT_MAX];
    char recovery_detail_text[SV_SYSTEM_BOOT_NOTICE_TEXT_MAX];
    bool exit_requested;
    bool active;
    bool initialized;
} sv_system_boot_t;

bool sv_system_boot_init(
    sv_system_boot_t *view,
    lv_obj_t *parent,
    const sv_system_boot_config_t *config);
bool sv_system_boot_show(
    sv_system_boot_t *view,
    const sv_system_boot_presentation_t *presentation,
    uint32_t now_ms);
void sv_system_boot_request_exit(
    sv_system_boot_t *view,
    uint32_t now_ms);
void sv_system_boot_step(
    sv_system_boot_t *view,
    uint32_t now_ms);
bool sv_system_boot_is_complete(
    const sv_system_boot_t *view);
void sv_system_boot_destroy(sv_system_boot_t *view);

#ifdef __cplusplus
}
#endif
