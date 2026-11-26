#include "slashvibe_ota_display_events.h"
#include "display_lifecycle.h"

/* Endpoints maintain events to the wiring of the display snapshot of the existing system; no UI or operations are awaited LVGL. */
#ifdef SLASHVIBE_OTA_UI
void sv_ota_display_begin(uint8_t target, size_t expected)
{
    display_lifecycle_enter_ota(expected, target == 2 ? "TX" : "RX");
}

void sv_ota_display_progress(uint8_t target, size_t written)
{
    (void)target;
    display_lifecycle_update_ota_written(written);
}

void sv_ota_display_verifying(uint8_t target)
{
    (void)target;
    display_lifecycle_begin_ota_verification();
}
#endif
