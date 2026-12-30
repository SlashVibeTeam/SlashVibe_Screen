#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_SYSTEM_OTA_TITLE_TEXT_MAX = 64,
    SV_SYSTEM_OTA_STATUS_TEXT_MAX = 96,
    SV_SYSTEM_OTA_PERCENT_TEXT_MAX = 8,
};

typedef enum {
    SV_SYSTEM_OTA_RECEIVING = 0,
    SV_SYSTEM_OTA_INSTALLING,
    SV_SYSTEM_OTA_VERIFYING,
    SV_SYSTEM_OTA_READY_TO_RESTART,
    SV_SYSTEM_OTA_CANCELLED,
    SV_SYSTEM_OTA_CHECKING_HEALTH,
    SV_SYSTEM_OTA_UNCONFIRMED,
} sv_system_ota_phase_t;

typedef struct {
    bool workflow;
    uint8_t workflow_phase, target, ordinal, total;
    sv_system_ota_phase_t phase;
    const char *partition;
    size_t expected_size;
    size_t written;
} sv_system_ota_presentation_t;

typedef struct {
    bool visible;
    bool progress_visible;
    uint8_t percent;
    char title[SV_SYSTEM_OTA_TITLE_TEXT_MAX];
    char status[SV_SYSTEM_OTA_STATUS_TEXT_MAX];
    char percent_text[SV_SYSTEM_OTA_PERCENT_TEXT_MAX];
} sv_system_ota_view_model_t;

bool sv_system_ota_present(
    const sv_system_ota_presentation_t *presentation,
    sv_system_ota_view_model_t *out);

#ifdef __cplusplus
}
#endif
