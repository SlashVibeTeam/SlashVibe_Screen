#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    /* The two legacy bits remain reserved together as one transform field. */
    SV_SETTINGS_FIELD_JOYSTICK_DIRECTION = 1U << 0,
    SV_SETTINGS_FIELD_JOYSTICK_QUARTER_TURNS = 1U << 1,
    SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM =
        SV_SETTINGS_FIELD_JOYSTICK_DIRECTION | SV_SETTINGS_FIELD_JOYSTICK_QUARTER_TURNS,
    SV_SETTINGS_FIELD_BRIGHTNESS = 1U << 2,
    SV_SETTINGS_FIELD_SOUND_EFFECTS = 1U << 3,
    SV_SETTINGS_FIELD_STARTUP_SOUND = 1U << 4,
    SV_SETTINGS_FIELD_STARTUP_PRESET = 1U << 5,
    /* The legacy binary settings payload carries only these six bits. */
    SV_SETTINGS_FIELD_KNOWN_MASK = 0x3FU,
    SV_SETTINGS_FIELD_SPEAKER_VOLUME = 1U << 6,
    SV_SETTINGS_FIELD_ALL_MASK = SV_SETTINGS_FIELD_KNOWN_MASK | SV_SETTINGS_FIELD_SPEAKER_VOLUME,
};

typedef enum {
    SV_SETTINGS_SYNC_OK = 0,
    SV_SETTINGS_SYNC_INVALID_REQUEST = 1,
    SV_SETTINGS_SYNC_UNSUPPORTED_COMMAND = 2,
    SV_SETTINGS_SYNC_UNSUPPORTED_SCHEMA = 3,
    SV_SETTINGS_SYNC_UNKNOWN_FIELD = 4,
    SV_SETTINGS_SYNC_UNSUPPORTED_FIELD = 5,
    SV_SETTINGS_SYNC_INVALID_VALUE = 6,
    SV_SETTINGS_SYNC_REVISION_CONFLICT = 7,
    SV_SETTINGS_SYNC_APPLY_FAILED = 8,
    SV_SETTINGS_SYNC_PERSIST_FAILED = 9,
    SV_SETTINGS_SYNC_REQUEST_ID_REUSED = 10,
    SV_SETTINGS_SYNC_BUSY = 11,
} sv_settings_sync_status_t;

enum {
    SV_SETTINGS_STARTUP_PRESET_COUNT = 3,
    SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS = 10000,
};

typedef enum {
    SV_SETTINGS_SPEAKER_VOLUME_UNSET = 0,
    SV_SETTINGS_SPEAKER_VOLUME_SET,
    SV_SETTINGS_SPEAKER_VOLUME_UNAVAILABLE,
} sv_settings_speaker_volume_state_t;

typedef struct {
    uint32_t revision;
    uint8_t joystick_transform;
    uint8_t brightness_percent;
    bool sound_effects;
    bool startup_sound_enabled;
    uint8_t startup_preset;
    uint16_t speaker_volume_bps;
    sv_settings_speaker_volume_state_t speaker_volume_state;
} sv_settings_t;
