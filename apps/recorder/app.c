#include "sv_app.h"
#include "pages/meter.h"

const sv_app_t sv_selected_app = {
    .create_page = recorder_meter_create,
    .update_page = recorder_meter_update,
    .refresh_before_wake = recorder_meter_refresh,
};
