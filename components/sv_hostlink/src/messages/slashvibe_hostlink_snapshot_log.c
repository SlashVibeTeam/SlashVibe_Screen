#include "slashvibe_hostlink_snapshot_log.h"

#include "esp_log.h"

static const char *TAG = "slashvibe_hostlink";

void slashvibe_hostlink_snapshot_log(const slashvibe_hostlink_snapshot_log_t *summary)
{
    if(summary == NULL || !summary->available) {
        return;
    }

    if(!summary->has_card) {
        ESP_LOGD(TAG, "Display snapshot blank sequence=%llu",
                 (unsigned long long)summary->snapshot_sequence);
        return;
    }

    ESP_LOGD(TAG, "Snapshot cards=%u selected=%u provider=%s state=%s title=\"%s\" sequence=%llu",
             summary->count,
             summary->selected_index,
             slashvibe_provider_name(summary->provider),
             slashvibe_board_state_name(summary->board_state),
             summary->title,
             (unsigned long long)summary->snapshot_sequence);
}
