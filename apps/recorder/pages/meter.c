#include "meter.h"
#include "sv_mic/sv_mic_audio.h"
#include "sv_mic/sv_mic_power.h"
#include <stdio.h>

static lv_obj_t *meter;
static int last_percent = -1;
static sv_mic_tx_battery_t last_power;

bool recorder_meter_refresh(void)
{
    if(meter == NULL) return false;
    float level = sv_mic_audio_level();
    int percent = level > 0.0f ? (level >= 1.0f ? 100 : (int)(100.0f * level)) : 0;
    sv_mic_tx_battery_t power;
    if(sv_mic_tx_battery_read(&power) != ESP_OK) return false;
    if(percent != last_percent || last_power.valid != power.valid ||
       last_power.percent != power.percent || last_power.sample.freshness != power.sample.freshness) {
        char battery[24];
        if(power.valid) snprintf(battery, sizeof(battery), "%u%%", (unsigned)power.percent);
        else snprintf(battery, sizeof(battery), "%s", power.sample.freshness == SV_MIC_NO_SAMPLE ? "No sample" : "Unavailable");
        lv_label_set_text_fmt(meter, "Mic level: %d%%\nTX battery: %s%s", percent, battery,
                              power.sample.freshness == SV_MIC_STALE ? " (stale)" : "");
        last_power = power;
        last_percent = percent;
    }
    return true;
}

bool recorder_meter_create(lv_obj_t *parent)
{
    meter = lv_label_create(parent);
    if(meter == NULL) return false;
    lv_obj_set_style_text_color(meter, lv_color_hex(0xffffff), 0);
    lv_obj_center(meter);
    last_percent = -1;
    return recorder_meter_refresh();
}

void recorder_meter_update(bool fade_active, bool overlay_allowed)
{
    (void)overlay_allowed;
    if(!fade_active) (void)recorder_meter_refresh();
}
