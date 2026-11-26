#include "sv_app.h"
#include "sv_hostlink_task_receiver.h"
#include "pages/tasks.h"

const sv_app_t sv_selected_app = {
    .hostlink = {.receiver = &sv_hostlink_task_receiver},
    .create_page = task_reader_create,
    .update_page = task_reader_update,
    .refresh_before_wake = task_reader_refresh,
};
