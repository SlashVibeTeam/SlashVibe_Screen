#pragma once

#include "sv_ctl1_session.h"

const char *sv_ctl1_settings_read(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_settings_apply(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
const char *sv_ctl1_settings_diag(const sv_ctl1_device_t *, sv_ctl1_value_t, char *, size_t);
