#include "sv_system_ota_presentation.h"

#include <stdio.h>
#include <string.h>

static uint8_t percent_for(size_t written, size_t expected_size)
{
    if(expected_size == 0U) return 0U;
    uint64_t percent = ((uint64_t)written * 100U) / expected_size;
    return percent > 100U ? 100U : (uint8_t)percent;
}

bool sv_system_ota_present(
    const sv_system_ota_presentation_t *presentation,
    sv_system_ota_view_model_t *out)
{
    if(presentation == NULL || out == NULL) return false;
    memset(out, 0, sizeof(*out));
    snprintf(out->title, sizeof(out->title), "Firmware update");
    out->progress_visible = true;

    if(presentation->phase == SV_SYSTEM_OTA_CHECKING_HEALTH) {
        out->visible = true;
        out->progress_visible = false;
        snprintf(out->title, sizeof(out->title), "Checking update");
        snprintf(out->status, sizeof(out->status), "Do not power off or disconnect USB");
        return true;
    }

    if(presentation->workflow) {
        const char *target = presentation->target == 1 ? "P4" : (presentation->target == 2 ? "TX" : "RX");
        out->visible = presentation->workflow_phase != 0;
        out->percent = percent_for(presentation->written, presentation->expected_size);
        switch(presentation->workflow_phase) {
        case 1: snprintf(out->status, sizeof(out->status), "Connect controller. Keep USB connected."); out->percent = 0; break;
        case 2: snprintf(out->status, sizeof(out->status), "Updating %s (%u/%u). Keep USB connected.", target, presentation->ordinal, presentation->total); break;
        case 3: snprintf(out->status, sizeof(out->status), "Verifying %s (%u/%u). Keep USB connected.", target, presentation->ordinal, presentation->total); out->percent = 100; break;
        case 4: snprintf(out->status, sizeof(out->status), "Update complete"); out->percent = 100; break;
        case 5: snprintf(out->status, sizeof(out->status), "Update needs attention. Check Mac."); break;
        default: out->visible = false; break;
        }
        snprintf(out->percent_text, sizeof(out->percent_text), "%u%%", out->percent);
        return true;
    }

    switch(presentation->phase) {
    case SV_SYSTEM_OTA_UNCONFIRMED:
        out->visible = true;
        out->progress_visible = false;
        snprintf(out->status, sizeof(out->status), "Update needs attention. Check Mac.");
        break;
    case SV_SYSTEM_OTA_INSTALLING:
        out->visible = true;
        out->percent = percent_for(presentation->written,
                                   presentation->expected_size);
        (void)snprintf(out->status,
                       sizeof(out->status),
                       "Installing update");
        break;
    case SV_SYSTEM_OTA_VERIFYING:
        out->visible = true;
        out->percent = 100U;
        (void)snprintf(out->status,
                       sizeof(out->status),
                       "Verifying update");
        break;
    case SV_SYSTEM_OTA_READY_TO_RESTART:
        out->visible = true;
        out->percent = 100U;
        (void)snprintf(out->status,
                       sizeof(out->status),
                       "Ready to restart");
        break;
    case SV_SYSTEM_OTA_CANCELLED:
        out->visible = true;
        out->percent = percent_for(presentation->written,
                                   presentation->expected_size);
        (void)snprintf(out->status,
                       sizeof(out->status),
                       "Update failed");
        break;
    case SV_SYSTEM_OTA_RECEIVING:
    default: {
        const char *partition = presentation->partition != NULL &&
                                presentation->partition[0] != '\0' ?
            presentation->partition : "OTA image";
        size_t size_kb = presentation->expected_size / 1024U;
        if(presentation->expected_size % 1024U != 0U) ++size_kb;
        out->visible = true;
        out->percent = percent_for(presentation->written,
                                   presentation->expected_size);
        (void)snprintf(out->status,
                       sizeof(out->status),
                       "Receiving %s (%zu KB)",
                       partition,
                       size_kb);
        break;
    }
    }
    (void)snprintf(out->percent_text,
                   sizeof(out->percent_text),
                   "%u%%",
                   out->percent);
    return true;
}
