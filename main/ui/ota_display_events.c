#include "slashvibe_ota_display_events.h"
#include "display_lifecycle.h"

/* Endpoints maintain events to the wiring of the display snapshot of the existing system; no UI or operations are awaited LVGL. */
#ifdef SLASHVIBE_OTA_UI
uint32_t sv_ota_display_begin(uint8_t target, size_t expected, uint32_t revision)
{
    return display_lifecycle_begin_controller_ota(target, expected, revision);
}

void sv_ota_display_progress(uint32_t id, size_t written)
{
    display_lifecycle_controller_progress(id, written);
}

void sv_ota_display_verifying(uint32_t id)
{
    display_lifecycle_controller_verifying(id);
}

void sv_ota_display_query(uint32_t id, uint32_t running_revision, bool end_sent)
{
    display_lifecycle_controller_query(id, running_revision, end_sent);
}
#endif
