#include "slashvibe_main_profile.h"

#include <string.h>

typedef struct {
    const char *alias;
    const char *profile;
} slashvibe_main_profile_alias_t;

static const slashvibe_main_profile_alias_t MAIN_PROFILE_ALIASES[] = {
    {"TXT", "txt"},
    {"LCDTEST", "lcdtest"},
    {"LCDTEST888", "lcdtest888"},
    {"LCDTEST500", "lcdtest500"},
    {"LCDTEST888500", "lcdtest888500"},
    {"LCDTEST-HS", "lcdtest-hs"},
    {"TXT888", "txt888"},
    {"TXT1000", "txt1000"},
    {"TXT8881000", "txt8881000"},
    {"TXTLOW", "txtlow"},
    {"TXTLOW1000", "txtlow1000"},
    {"TXT1LANE", "txt1lane"},
    {"TXTALT", "txtalt"},
    {"TXTALT1000", "txtalt1000"},
    {"TXTCMD", "txtcmd"},
    {"TXTCMD888", "txtcmd888"},
    {"CMDPI", "cmdpi"},
    {"CMDPI888", "cmdpi888"},
    {"CMDPISEQ", "cmdpiseq"},
    {"CMDPISEQ888", "cmdpiseq888"},
    {"CMD", "cmd"},
    {"CMDTEST", "cmdtest"},
};

const char *slashvibe_main_start_profile_normalize(const char *profile,
                                                   const char *default_profile)
{
    if(profile == NULL) {
        return default_profile;
    }

    for(size_t i = 0; i < sizeof(MAIN_PROFILE_ALIASES) / sizeof(MAIN_PROFILE_ALIASES[0]); ++i) {
        if(strcmp(profile, MAIN_PROFILE_ALIASES[i].alias) == 0) {
            return MAIN_PROFILE_ALIASES[i].profile;
        }
    }

    return profile;
}
