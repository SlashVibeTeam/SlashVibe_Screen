#include "slashvibe_dashboard_command_ops.h"

#include <stddef.h>

bool slashvibe_dashboard_command_has_ops(const slashvibe_dashboard_command_ops_t *ops)
{
    return ops != NULL &&
           ops->set_page != NULL &&
           ops->get_page != NULL &&
           ops->page_name != NULL &&
           ops->next_page != NULL &&
           ops->prev_page != NULL &&
           ops->focus_next != NULL &&
           ops->focus_prev != NULL &&
           ops->focus_set != NULL &&
           ops->get_focus != NULL &&
           ops->get_count != NULL &&
           ops->get_task != NULL &&
           ops->open_detail != NULL &&
           ops->scroll_by != NULL &&
           ops->scroll_to_top != NULL &&
           ops->scroll_to_bottom != NULL &&
           ops->get_scroll_y != NULL &&
           ops->get_detail_interaction != NULL;
}
