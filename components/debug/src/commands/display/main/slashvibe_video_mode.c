#include "slashvibe_video_mode.h"

#include <stddef.h>
#include <string.h>

typedef struct {
    const char *alias;
    const char *mode;
} slashvibe_video_mode_alias_t;

static const slashvibe_video_mode_alias_t VIDEO_MODE_ALIASES[] = {
    {"BURST", "burst"},
    {"PULSE", "pulse"},
    {"EVENT", "event"},
};

const char *slashvibe_video_mode_normalize(const char *mode)
{
    if(mode == NULL) {
        return NULL;
    }

    for(size_t i = 0; i < sizeof(VIDEO_MODE_ALIASES) / sizeof(VIDEO_MODE_ALIASES[0]); ++i) {
        if(strcmp(mode, VIDEO_MODE_ALIASES[i].alias) == 0) {
            return VIDEO_MODE_ALIASES[i].mode;
        }
    }

    return mode;
}
