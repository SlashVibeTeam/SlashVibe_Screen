#include "hostlink/ctl1_settings.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "sv_settings.h"

static const char *speaker_volume_state_name(sv_settings_speaker_volume_state_t state)
{
    switch (state) {
        case SV_SETTINGS_SPEAKER_VOLUME_UNSET: return "unset";
        case SV_SETTINGS_SPEAKER_VOLUME_SET: return "set";
        default: return "unavailable";
    }
}

static const char *snapshot(const sv_settings_view_t *view, char *out, size_t size)
{
    const sv_settings_t *v = &view->snapshot;
    char speaker_volume[80] = "";
    if (view->supports_speaker_volume) {
        int n = snprintf(speaker_volume, sizeof(speaker_volume),
            ",\"speaker_volume_bps\":%u,\"speaker_volume_state\":\"%s\"",
            (unsigned)v->speaker_volume_bps, speaker_volume_state_name(v->speaker_volume_state));
        if (n < 0 || (size_t)n >= sizeof(speaker_volume)) {
            return "too_large";
        }
    }
    int n = snprintf(out, size, "{\"revision\":%" PRIu32 ",\"values\":{\"brightness_percent\":%u,"
        "\"joystick_transform\":%u,\"sound_effects\":%s,\"startup_sound_enabled\":%s,"
        "\"startup_preset\":%u%s},\"persistence\":\"%s\"}", v->revision, (unsigned)v->brightness_percent,
        (unsigned)v->joystick_transform, v->sound_effects ? "true" : "false",
        v->startup_sound_enabled ? "true" : "false", (unsigned)v->startup_preset,
        speaker_volume, sv_settings_persistence_name(view->persistence));
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

static const char *read_view(sv_ctl1_value_t args, sv_settings_view_t *view)
{
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    esp_err_t status = sv_settings_read_view(view, 0);
    if(status == ESP_OK) return NULL;
    return status == ESP_ERR_TIMEOUT ? "busy" : "unavailable";
}

const char *sv_ctl1_settings_read(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    sv_settings_view_t view;
    const char *code = read_view(args, &view);
    return code ? code : snapshot(&view, out, size);
}

const char *sv_ctl1_settings_diag(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    sv_settings_view_t view;
    const char *code = read_view(args, &view);
    if(code) return code;
    int n = snprintf(out, size, "{\"load_errors\":%" PRIu32 ",\"save_errors\":%" PRIu32
        ",\"persistence\":\"%s\"}", view.load_errors, view.save_errors, sv_settings_persistence_name(view.persistence));
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

static bool uint_field(sv_ctl1_value_t changes, const char *name, uint8_t *out,
                       uint32_t bit, uint32_t *mask, unsigned *count)
{
    sv_ctl1_value_t member = sv_ctl1_json_member(changes, name);
    if(!member.size) return true;
    uint32_t n;
    if(!sv_ctl1_json_uint(member, &n) || n > UINT8_MAX) return false;
    *out = (uint8_t)n;
    *mask |= bit;
    ++*count;
    return true;
}

static bool bool_field(sv_ctl1_value_t changes, const char *name, bool *out,
                       uint32_t bit, uint32_t *mask, unsigned *count)
{
    sv_ctl1_value_t member = sv_ctl1_json_member(changes, name);
    if(!member.size) return true;
    if(member.size == 4 && memcmp(member.text, "true", 4) == 0) *out = true;
    else if(member.size == 5 && memcmp(member.text, "false", 5) == 0) *out = false;
    else return false;
    *mask |= bit;
    ++*count;
    return true;
}

static bool speaker_volume_field(sv_ctl1_value_t changes, uint16_t *bps,
                                  uint32_t *mask, unsigned *count)
{
    sv_ctl1_value_t member = sv_ctl1_json_member(changes, "speaker_volume_bps");
    if (!member.size) {
        return true;
    }
    uint32_t value;
    if (!sv_ctl1_json_uint(member, &value) || value > SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS) {
        return false;
    }
    *bps = (uint16_t)value;
    *mask |= SV_SETTINGS_FIELD_SPEAKER_VOLUME;
    ++*count;
    return true;
}

const char *sv_ctl1_settings_apply(const sv_ctl1_device_t *d, sv_ctl1_value_t args, char *out, size_t size)
{
    (void)d;
    uint32_t revision, mask = 0;
    unsigned count = 0;
    sv_settings_t patch = {0};
    sv_ctl1_value_t changes = sv_ctl1_json_member(args, "changes");
    if(sv_ctl1_json_count(args) != 2 ||
       !sv_ctl1_json_uint(sv_ctl1_json_member(args, "expected_revision"), &revision) ||
       !changes.size || changes.text[0] != '{' ||
       !uint_field(changes, "brightness_percent", &patch.brightness_percent, SV_SETTINGS_FIELD_BRIGHTNESS, &mask, &count) ||
       !uint_field(changes, "joystick_transform", &patch.joystick_transform, SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM, &mask, &count) ||
       !uint_field(changes, "startup_preset", &patch.startup_preset, SV_SETTINGS_FIELD_STARTUP_PRESET, &mask, &count) ||
       !bool_field(changes, "sound_effects", &patch.sound_effects, SV_SETTINGS_FIELD_SOUND_EFFECTS, &mask, &count) ||
       !bool_field(changes, "startup_sound_enabled", &patch.startup_sound_enabled, SV_SETTINGS_FIELD_STARTUP_SOUND, &mask, &count) ||
       !speaker_volume_field(changes, &patch.speaker_volume_bps, &mask, &count) ||
       !count || count != sv_ctl1_json_count(changes)) return "invalid_argument";
    sv_settings_view_t view;
    switch(sv_settings_apply_deferred(revision, mask, &patch, &view)) {
    case SV_SETTINGS_SYNC_OK: return snapshot(&view, out, size);
    case SV_SETTINGS_SYNC_REVISION_CONFLICT: return sv_ctl1_conflict(out, size, view.snapshot.revision);
    case SV_SETTINGS_SYNC_BUSY: return "busy";
    case SV_SETTINGS_SYNC_APPLY_FAILED: return view.runtime_consistent ? "io_error" : "outcome_unknown";
    case SV_SETTINGS_SYNC_PERSIST_FAILED: return "unavailable";
    default: return "invalid_argument";
    }
}
