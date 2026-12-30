#include <stdio.h>
#include "slashvibe_dashboard_lvgl_detail_surfaces.h"

#include "slashvibe_dashboard_lvgl_detail_presentation.h"
#include "slashvibe_dashboard_lvgl_detail_surface_internal.h"

#ifdef SV_DETAIL_MARKDOWN_ENABLE
#include "markdown_view.h"
#ifdef SV_DETAIL_MARKDOWN_SIMULATOR
extern const char *sv_md_sim_full_reply(const char *preview);
#endif
/* Only the reply surface is replaced. Geometry outside the reply belongs to main. */
static int32_t render_markdown_reply(sv_dashboard_lvgl_detail_page_t *page,
                                     const char *body, int32_t body_y)
{
#ifdef SV_DETAIL_MARKDOWN_SIMULATOR
    body=sv_md_sim_full_reply(body);
#endif
    if(!body || !body[0] || !page->config.markdown_fonts.body) {
        if(page->markdown_body)lv_obj_add_flag(sv_md_view_object(page->markdown_body),LV_OBJ_FLAG_HIDDEN);
        return 0;
    }
    if(!page->markdown_body) {
        page->markdown_body=sv_md_view_create(page->main_content,page->config.markdown_fonts);
        if(!page->markdown_body)return 0;
        lv_obj_t *root=sv_md_view_object(page->markdown_body);
        lv_obj_set_height(root,LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(root,0,0);
        lv_obj_set_style_bg_opa(root,LV_OPA_TRANSP,0);
        lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);
    }
    lv_obj_t *root=sv_md_view_object(page->markdown_body);
    sv_md_result_t result=sv_md_view_set(page->markdown_body,body,strlen(body));
    if(result!=SV_MD_OK) {
        lv_obj_add_flag(root,LV_OBJ_FLAG_HIDDEN);
        LV_LOG_WARN("Markdown reply rejected (%d); using main's plain reply",result);
        return 0;
    }
    lv_obj_set_pos(root,SV_DASHBOARD_LVGL_DETAIL_INNER_X,body_y);
    lv_obj_remove_flag(root,LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(page->body,LV_OBJ_FLAG_HIDDEN);
    return body_y+sv_md_view_measure_height(page->markdown_body,SV_DASHBOARD_LVGL_DETAIL_INNER_W)+16;
}
#endif

/* The renderer storage is PSRAM-owned. Borrow its stable reply cache instead
 * of letting the hidden/plain fallback label allocate another 4 KiB in LVGL RAM. */
static void set_reply_label(sv_dashboard_lvgl_detail_page_t *page,const char *body)
{
    if(sv_detail_surface_cache_text(page->body_text,sizeof(page->body_text),body))
        lv_label_set_text_static(page->body,page->body_text);
}

bool sv_dashboard_lvgl_detail_main_is_loading(const sv_host_task_t *task)
{
    bool has_steps = task != NULL && task->semantic_detail_lists ?
        task->working_items != NULL && task->working_items->count > 0U :
        task != NULL && task->working_history != NULL &&
            task->working_history->count > 0U;
    return task != NULL && task->state == SV_HOST_TASK_RUN &&
           task->reply_text[0] == '\0' &&
           !has_steps;
}

static void hide_detail_waiting_options(sv_dashboard_lvgl_detail_page_t *page)
{
    sv_detail_surface_set_hidden(page->waiting_question, true);
    sv_detail_surface_set_hidden(page->waiting_done, true);
    page->waiting_has_done = false;
    page->waiting_rendered_option_count = 0;
    page->waiting_selected_option_index = UINT8_MAX;
    page->waiting_selected_option_id = 0U;
    page->waiting_options_start = 0;
    page->waiting_first_option_bottom = 0;
    page->waiting_options = (sv_detail_waiting_option_layout_t){0};
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS;
        ++index) {
        sv_detail_surface_set_hidden(page->waiting_option_container[index], true);
        sv_dashboard_lvgl_selection_glow_set_selected(
            &page->waiting_option_glow[index],
            false);
    }
}

static void render_detail_output_layout(
    sv_dashboard_lvgl_detail_page_t *page,
    const char *title,
    const char *body,
    int32_t content_height,
    int32_t body_y,
    bool show_title)
{
    sv_dashboard_lvgl_step_list_set_hidden(&page->main_steps, true);
    sv_detail_surface_set_hidden(page->content_divider, true);
    sv_detail_surface_set_hidden(page->current_marker, true);
    sv_detail_surface_set_hidden(page->current_spinner, true);
    sv_detail_surface_set_hidden(page->current_step, !show_title);
    sv_detail_surface_set_hidden(page->body, false);
    hide_detail_waiting_options(page);

    sv_detail_surface_set_label_font(page->current_step,
                   page->config.title);
    lv_obj_set_pos(page->current_step,
                   SV_DASHBOARD_LVGL_DETAIL_INNER_X,
                   SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y -
                   (page->waiting_header_fixed ? SV_DASHBOARD_LVGL_DETAIL_WAITING_HEADER_H : 0));
    lv_obj_set_size(page->current_step,
                    SV_DASHBOARD_LVGL_DETAIL_INNER_W,
                    44);
    lv_obj_set_style_text_color(
        page->current_step,
        lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
    sv_detail_surface_set_cached_label(page->current_step,
                     page->current_step_text,
                     sizeof(page->current_step_text),
                     show_title ? title : "");
    lv_obj_set_pos(page->body,
                   SV_DASHBOARD_LVGL_DETAIL_INNER_X,
                   body_y);
    lv_obj_set_size(page->body,
                    SV_DASHBOARD_LVGL_DETAIL_INNER_W,
                    content_height - body_y - 16);
    set_reply_label(page, body);
#ifdef SV_DETAIL_MARKDOWN_ENABLE
    int32_t reply_height=render_markdown_reply(page,body,body_y);
    if(reply_height>content_height)content_height=reply_height;
#endif
    page->main_content_height = content_height;
    lv_obj_set_height(page->main_content, content_height);
}

static void render_waiting_header(sv_dashboard_lvgl_detail_page_t *page,
                                  const sv_host_task_t *task,
                                  const sv_detail_interaction_t *interaction)
{
    bool waiting = task->state == SV_HOST_TASK_INPUT || task->state == SV_HOST_TASK_APPROVE;
    if(page->waiting_header_fixed != waiting) {
        /* Restore the colors dimmed for this layout before leaving it. */
        sv_dashboard_lvgl_detail_main_apply_host_dim(page, 0U);
        page->waiting_header_fixed = waiting;
        /* Waiting keeps the section header outside the scrolling document. */
        lv_obj_set_y(page->main_content_transition,
                     waiting ? 0 : SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
        lv_obj_set_height(page->main_content_transition, waiting ? lv_pct(100) :
                          SV_DASHBOARD_LVGL_DETAIL_TRACK_H - SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
        lv_obj_t *header = page->working_section_header.root;
        lv_obj_set_parent(header, waiting ? page->root : page->main_content);
        lv_obj_set_pos(header, SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_X,
                       SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y +
                       (waiting ? SV_DASHBOARD_LVGL_HEADER_H : 0));
        int32_t viewport_y = SV_DASHBOARD_LVGL_HEADER_H +
                             (waiting ? SV_DASHBOARD_LVGL_DETAIL_WAITING_HEADER_H : 0);
        page->viewport_height = SV_DASHBOARD_LVGL_SCREEN_H - viewport_y;
        lv_obj_set_pos(page->viewport, 0, viewport_y);
        lv_obj_set_height(page->viewport, page->viewport_height);
        int32_t scrollbar_height = waiting ? page->viewport_height - 40 :
                                              SV_DASHBOARD_LVGL_DETAIL_SCROLLBAR_H;
        lv_obj_set_pos(page->scrollbar.root, waiting ?
                           SV_DASHBOARD_LVGL_DETAIL_WAITING_SCROLLBAR_X :
                           SV_DASHBOARD_LVGL_DETAIL_SCROLLBAR_X,
                       waiting ? viewport_y + 20 : SV_DASHBOARD_LVGL_DETAIL_SCROLLBAR_Y);
        lv_obj_set_height(page->scrollbar.root, scrollbar_height);
        page->scrollbar.track_height = scrollbar_height;
    }
    bool show_progress = waiting && task->waiting.question_total > 1U &&
                         task->waiting.question_index > 0U &&
                         task->waiting.question_index <= task->waiting.question_total;
    sv_detail_surface_set_hidden(page->waiting_progress, !show_progress);
    if(show_progress) {
        char progress[sizeof(page->waiting_progress_text)];
        snprintf(progress, sizeof(progress), "%u/%u", (unsigned)task->waiting.question_index,
                 (unsigned)task->waiting.question_total);
        sv_detail_surface_set_cached_label(page->waiting_progress, page->waiting_progress_text,
                                           sizeof(page->waiting_progress_text), progress);
    }
    if(!waiting) {
        page->waiting_hint[0] = '\0';
        return;
    }

    /* Copy naming the computer follows the platform the host reported. */
    const char *computer = sv_app_host_platform_name(page->host_platform);
    char right_to_open[sizeof(page->waiting_hint)];
    char completing[sizeof(page->waiting_hint)];
    char check[sizeof(page->waiting_hint)];
    snprintf(right_to_open, sizeof(right_to_open), "Right to open on %s", computer);
    snprintf(completing, sizeof(completing), "Completing on %s", computer);
    snprintf(check, sizeof(check), "Check on %s", computer);
    const char *hint = sv_detail_waiting_can_open(task) ? right_to_open : "Up/down to browse";
    char host_hint[sizeof(page->waiting_hint)];
    if(interaction && interaction->host_session_active) {
        sv_dashboard_lvgl_detail_main_format_host_hint(task, host_hint, sizeof(host_hint));
        hint = host_hint;
    } else if(task->waiting.completing_on_mac) {
        hint = completing;
    } else if(interaction != NULL && interaction->submission_unconfirmed) {
        hint = check;
    } else if(interaction != NULL && interaction->submission_failed) {
        hint = "Not sent · press again";
    } else if(interaction && interaction->is_waiting) {
        const uint8_t index = interaction->selected_option_index;
        const bool focused = interaction->waiting_focus == SV_DETAIL_WAITING_OPTIONS;
        hint = interaction->has_done ? "Turn to move · Press to check" :
                                       "Turn to pick · Press to confirm";
        if(focused && interaction->has_done && index == interaction->option_count) {
            hint = !interaction->checked_options ? "Check an option first" :
                sv_detail_waiting_can_submit(task, interaction, interaction->checked_options) ?
                "Press to send" : "Finish dictating Other";
        } else if(focused && index < task->waiting.option_count &&
                  task->waiting.options[index].kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK) {
            hint = "Press to go back";
        }
    }
    snprintf(page->waiting_hint, sizeof(page->waiting_hint), "%s", hint);
    /* Question content can swap on an animation tick without a new render revision. */
    sv_dashboard_lvgl_detail_section_header_t *header = &page->working_section_header;
    if(strcmp(header->title_text, "Waiting") == 0) {
        if(header->meta_transition_pending && !header->meta_transition_swapped) {
            sv_detail_surface_cache_text(header->pending_meta_text, sizeof(header->pending_meta_text),
                                         page->waiting_hint);
        } else {
            sv_detail_surface_set_cached_label(header->meta, header->meta_text,
                                               sizeof(header->meta_text), page->waiting_hint);
        }
    }
}

static void render_waiting_done(sv_dashboard_lvgl_detail_page_t *page,
                                const sv_host_task_t *task,
                                const sv_detail_interaction_t *interaction, int32_t row_y)
{
    sv_detail_surface_set_hidden(page->waiting_done, !page->waiting_has_done);
    if(!page->waiting_has_done) return;

    bool selected = interaction != NULL && interaction->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
                    interaction->selected_option_index == interaction->option_count;
    bool available = interaction != NULL &&
        sv_detail_waiting_can_submit(task, interaction, interaction->checked_options);
    lv_obj_set_pos(page->waiting_done, SV_DASHBOARD_LVGL_SCREEN_W - 30 -
                   SV_DASHBOARD_LVGL_DETAIL_WAITING_DONE_W, row_y);
    selected = selected && !interaction->host_session_active;
    lv_obj_set_style_border_opa(page->waiting_done, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_opa(page->waiting_done, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(page->waiting_done_label, lv_color_hex(available ?
        SV_DASHBOARD_LVGL_COLOR_WAITING : SV_DASHBOARD_LVGL_COLOR_DONE_DISABLED), 0);
}

static void resize_glow(sv_dashboard_lvgl_selection_glow_t *g, int32_t height)
{
    int32_t delta = height - lv_obj_get_height(g->edge);
    if(delta == 0) return;
    lv_obj_t *layers[] = {g->root, g->far_halo, g->halo, g->mid_halo,
        g->near_halo, g->inner_halo, g->edge, g->left_corner_clip,
        g->left_corner_edge, g->highlight};
    for(unsigned i = 0; i < sizeof(layers)/sizeof(layers[0]); ++i) {
        lv_obj_set_height(layers[i], lv_obj_get_height(layers[i]) + delta);
    }
    lv_obj_set_y(g->gradient_bottom, lv_obj_get_y(g->gradient_bottom) + delta);
}

static int32_t waiting_text_height(lv_obj_t *label, int32_t width)
{
    lv_point_t size;
    lv_text_get_size(&size, lv_label_get_text(label), lv_obj_get_style_text_font(label, 0),
                     lv_obj_get_style_text_letter_space(label, 0),
                     lv_obj_get_style_text_line_space(label, 0), width, LV_TEXT_FLAG_NONE);
    return size.y;
}

static void render_detail_waiting_layout(
    sv_dashboard_lvgl_detail_page_t *page,
    const sv_host_task_t *task,
    const sv_detail_interaction_t *interaction,
    const char *body)
{
    sv_dashboard_lvgl_step_list_set_hidden(&page->main_steps, true);
    sv_detail_surface_set_hidden(page->content_divider, true);
    sv_detail_surface_set_hidden(page->current_marker, true);
    sv_detail_surface_set_hidden(page->current_spinner, true);
    sv_detail_surface_set_hidden(page->current_step, true);
    sv_detail_surface_set_hidden(page->body, true);

    set_reply_label(page, body);

    /* Measure the prompt, rows, borders and scroll anchors once when binding content.
     * The animation only changes each row's highlight intensity. */
    const int32_t question_y = SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y -
                               SV_DASHBOARD_LVGL_DETAIL_WAITING_HEADER_H;
    const int32_t row_width = SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W;
    const int32_t text_width = row_width - 90;
    const int32_t padding = 12, gap = 8;
    sv_detail_surface_set_cached_label(page->waiting_question, page->waiting_question_text,
                                      sizeof(page->waiting_question_text), task->waiting.question);
    sv_detail_surface_set_hidden(page->waiting_question, false);
    int32_t question_height = waiting_text_height(page->waiting_question, row_width);
    lv_obj_set_pos(page->waiting_question, SV_DASHBOARD_LVGL_DETAIL_INNER_X, question_y);
    lv_obj_set_size(page->waiting_question, row_width, question_height);
    const int32_t first_y = question_y + question_height + 12;
    const int32_t focus_y = SV_DASHBOARD_LVGL_DETAIL_WAITING_FOCUS_Y;
    int32_t next_y = first_y;
    page->waiting_options_start = first_y > focus_y ? first_y - focus_y : 0;
    page->waiting_rendered_option_count = task->waiting.option_count;
    page->waiting_has_done = sv_detail_waiting_has_done(task);
    page->waiting_selected_option_index = UINT8_MAX;
    page->waiting_selected_option_id = 0U;
    sv_detail_waiting_option_layout_t *layout = &page->waiting_options;
    *layout = (sv_detail_waiting_option_layout_t){.count = task->waiting.option_count};
    for(uint8_t index = 0U;
        index < SV_HOST_MAX_WAITING_ROWS;
        ++index) {
        lv_obj_t *container =
            page->waiting_option_container[index];
        if(index >= task->waiting.option_count) {
            sv_detail_surface_set_hidden(container, true);
            sv_dashboard_lvgl_selection_glow_set_selected(
                &page->waiting_option_glow[index],
                false);
            continue;
        }
        const bool back = task->waiting.options[index].kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK;
        const bool checked = interaction && (interaction->checked_options & (1U << index));
        lv_obj_t *checkbox = page->waiting_option_checkbox[index];
        lv_obj_t *key = page->waiting_option_key[index];
        static const char *const letters[SV_HOST_MAX_WAITING_OPTIONS] = {"A", "B", "C", "D", "E", "F"};
        const bool multi = !back && page->waiting_has_done;
        const char *key_text = back ? LV_SYMBOL_LEFT : multi ? LV_SYMBOL_OK : letters[index];
        lv_obj_set_style_border_width(checkbox, multi ? 2 : 0, 0);
        lv_obj_set_style_bg_color(checkbox, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WAITING), 0);
        lv_obj_set_style_bg_opa(checkbox, multi && checked ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_font(key, multi || back ? LV_FONT_DEFAULT : page->config.current_step, 0);
        if(strcmp(lv_label_get_text(key), key_text)) lv_label_set_text_static(key, key_text);
        lv_obj_set_style_text_color(key, lv_color_hex(multi ? SV_DASHBOARD_LVGL_COLOR_SCREEN :
                                                     SV_DASHBOARD_LVGL_COLOR_WAITING), 0);
        sv_detail_surface_set_hidden(key, multi && !checked);
        /* Only the trailing blank spaces in the displayed text should be removed. The option labels and the line breaks in the main text should be retained. */
        char option_text[SV_HOST_WAITING_OPTION_LABEL_MAX + 1];
        memcpy(option_text, task->waiting.options[index].label, sizeof(option_text));
        option_text[sizeof(option_text) - 1U] = '\0';
        size_t text_length = strlen(option_text);
        while(text_length > 0U &&
              (option_text[text_length - 1U] == '\n' ||
               option_text[text_length - 1U] == '\r' ||
               option_text[text_length - 1U] == ' ' ||
               option_text[text_length - 1U] == '\t')) {
            option_text[--text_length] = '\0';
        }
        const bool expanded = checked &&
            task->waiting.options[index].kind == SV_HOST_WAITING_OPTION_OTHER;
        char expanded_text[sizeof(option_text) + sizeof(interaction->other_text) + 64];
        const char *line = option_text;
        if(expanded) {
            const char *status = interaction->other_listening ? "Dictating" :
                interaction->other_failed ? "Try dictating again" :
                interaction->adopted_dictation_round ? "" : "Use the voice key to answer";
            snprintf(expanded_text, sizeof(expanded_text), "%s\n%s%s%s", option_text,
                     interaction->other_text, interaction->other_text[0] && *status ? "\n" : "", status);
            line = expanded_text;
        }
        lv_obj_t *label = page->waiting_option[index];
        if(strcmp(lv_label_get_text(label), line)) lv_label_set_text(label, line);
        int32_t text_height = waiting_text_height(label, text_width);
        const int32_t box_size = SV_DASHBOARD_LVGL_DETAIL_WAITING_CHECKBOX_SIZE;
        int32_t height = (text_height > box_size ? text_height : box_size) + 2 * padding;
        sv_dashboard_lvgl_selection_glow_t *glow = &page->waiting_option_glow[index];
        lv_obj_set_pos(container, SV_DASHBOARD_LVGL_DETAIL_INNER_X, next_y);
        lv_obj_set_size(container, row_width, height);
        lv_obj_set_pos(label, 60, (height - text_height) / 2);
        lv_obj_set_size(label, text_width, text_height);
        lv_obj_set_pos(checkbox, 22, (height - box_size) / 2);
        lv_obj_set_pos(glow->root, SV_DASHBOARD_LVGL_DETAIL_INNER_X, next_y);
        resize_glow(glow, height);
        layout->offsets[index] = next_y - first_y;
        int32_t overflow = height - (page->viewport_height - focus_y);
        layout->read_tail[index] = overflow > 0 ? overflow : 0;
        if(index == 0U) page->waiting_first_option_bottom = next_y + height;
        next_y += height + gap;

        bool selected = interaction && interaction->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
                        interaction->selected_option_index == index;
        if(selected) {
            page->waiting_selected_option_index = index;
            page->waiting_selected_option_id = task->waiting.options[index].option_id;
        }
        if(!page->config.staggered_page_motion) {
            /* The joystick focus is on the Mac; no local row is focused. */
            sv_dashboard_lvgl_selection_glow_set_selected(
                glow, selected && !(interaction && interaction->host_session_active));
        }
        lv_obj_set_style_text_color(
            page->waiting_option[index],
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
        sv_detail_surface_set_hidden(container, false);
    }

    const int32_t bottom_button_y = page->viewport_height - SV_DASHBOARD_LVGL_DETAIL_WAITING_DONE_BOTTOM -
                                    SV_DASHBOARD_LVGL_DETAIL_WAITING_DONE_H;
    const int32_t done_y = next_y > bottom_button_y ? next_y : bottom_button_y;
    render_waiting_done(page, task, interaction, done_y);
    int32_t height = next_y - gap + 24;
    if(page->waiting_has_done) {
        layout->offsets[layout->count++] = done_y - first_y;
        height = done_y + SV_DASHBOARD_LVGL_DETAIL_WAITING_DONE_H +
                 SV_DASHBOARD_LVGL_DETAIL_WAITING_DONE_BOTTOM;
    }
    if(height < page->viewport_height) height = page->viewport_height;
    page->main_content_height = height;
    lv_obj_set_height(page->waiting_content, height);
    lv_obj_set_height(page->main_content,
                      page->main_content_height);
}

void sv_dashboard_lvgl_detail_main_render(sv_dashboard_lvgl_detail_page_t *page,
                               const sv_host_task_t *task,
                               const sv_detail_interaction_t *interaction)
{
    sv_dashboard_lvgl_detail_presentation_t presentation;
    if(!sv_dashboard_lvgl_detail_present(task, &presentation)) return;
    render_waiting_header(page, task, interaction);
    bool waiting = sv_dashboard_lvgl_detail_waiting_visible(task);
    bool waiting_without_options = !waiting &&
        (task->state == SV_HOST_TASK_INPUT || task->state == SV_HOST_TASK_APPROVE);
    bool waiting_has_body = waiting_without_options &&
        (task->progress_text[0] != '\0' || task->reply_text[0] != '\0');
#ifdef SV_DETAIL_MARKDOWN_ENABLE
    bool has_reply=task->state==SV_HOST_TASK_RUN?task->reply_text[0]!='\0':
        (task->state==SV_HOST_TASK_CHECK || task->state==SV_HOST_TASK_ERROR ||
         task->state==SV_HOST_TASK_IDLE ||
         waiting_has_body) && presentation.body[0]!='\0';
    if(page->markdown_body && !has_reply)
        lv_obj_add_flag(sv_md_view_object(page->markdown_body),LV_OBJ_FLAG_HIDDEN);
#endif
    /* Header geometry is derived from the complete target state on every
     * render. The page transition controller decides when this target is
     * committed, so no state branch may inherit a previous anchor. */
    if(!page->waiting_header_fixed) {
        lv_obj_set_y(page->working_section_header.root,
                     SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y);
    }
    const slashvibe_working_history_t *history = task->working_history;
    const slashvibe_working_items_t *working_items = task->working_items;
    bool loading = sv_dashboard_lvgl_detail_main_is_loading(task);
    bool show_steps = task->state == SV_HOST_TASK_RUN &&
        (task->semantic_detail_lists ?
            (working_items != NULL && working_items->count > 0U) :
            (history != NULL && history->count > 0U));
    int32_t steps_height = task->semantic_detail_lists ?
        sv_dashboard_lvgl_step_list_render_working_items(
            &page->main_steps, show_steps ? working_items : NULL, 3U) :
        sv_dashboard_lvgl_step_list_render(
            &page->main_steps, show_steps ? history : NULL, 3U);
    sv_dashboard_lvgl_step_list_set_hidden(&page->main_steps,
                                           !show_steps);

    if(waiting_without_options && task->waiting.question_type >= 3) {
        const int32_t body_y = SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y + 52 -
                               SV_DASHBOARD_LVGL_DETAIL_WAITING_HEADER_H;
        lv_point_t measured;
        lv_text_get_size(&measured, task->waiting.question, lv_obj_get_style_text_font(page->body, 0),
                         lv_obj_get_style_text_letter_space(page->body, 0),
                         lv_obj_get_style_text_line_space(page->body, 0),
                         SV_DASHBOARD_LVGL_DETAIL_INNER_W, LV_TEXT_FLAG_NONE);
        int32_t content_height = body_y + measured.y + 24;
        if(content_height < page->viewport_height) content_height = page->viewport_height;
        snprintf(page->open_on_host_text, sizeof(page->open_on_host_text), "Open on %s",
                 sv_app_host_platform_name(page->host_platform));
        render_detail_output_layout(page, task->waiting.can_open_host_session ?
                                    page->open_on_host_text : "Answer in the original app",
                                    task->waiting.question,
                                    content_height, body_y, true);
        return;
    }
    if(loading || (waiting_without_options && !waiting_has_body)) {
        sv_detail_surface_set_hidden(page->content_divider, true);
        sv_detail_surface_set_hidden(page->current_marker, true);
        sv_detail_surface_set_hidden(page->current_spinner, true);
        sv_detail_surface_set_hidden(page->current_step, true);
        sv_detail_surface_set_hidden(page->body, true);
        hide_detail_waiting_options(page);
        page->main_content_height =
            SV_DASHBOARD_LVGL_DETAIL_LOADING_VIEWPORT_H;
        lv_obj_set_height(page->main_content,
                          page->main_content_height);
        return;
    }

    /* Waiting without structured choices shares Working's body-only layout. */
    if(waiting_without_options ||
       (task->state == SV_HOST_TASK_RUN && !show_steps &&
        task->reply_text[0] != '\0')) {
        render_detail_output_layout(page,
                                    "",
                                    presentation.body,
                                    480,
                                    SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y -
                                    (waiting_without_options ?
                                        SV_DASHBOARD_LVGL_DETAIL_WAITING_HEADER_H : 0),
                                    false);
        return;
    }

    if(task->state == SV_HOST_TASK_CHECK ||
       task->state == SV_HOST_TASK_IDLE) {
        render_detail_output_layout(page,
                                    presentation.current_step,
                                    presentation.body,
                                    520,
                                    132,
                                    true);
        return;
    }

    if(task->state == SV_HOST_TASK_ERROR) {
        bool has_title = task->title[0] != '\0';
        render_detail_output_layout(
            page,
            task->title,
            presentation.body,
            has_title ? 520 : 420,
            has_title ? 132 : SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y,
            has_title);
        return;
    }

    if(waiting) {
        render_detail_waiting_layout(page,
                                     task,
                                     interaction,
                                     presentation.body);
        return;
    }

    if(task->state == SV_HOST_TASK_RUN) {
        /* The live summary occupies the former title row as plain body copy. */
        int32_t content_start = SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y;
        int32_t divider_y = content_start + steps_height + 20;
        int32_t body_y = divider_y + 21;
        const lv_font_t *font = lv_obj_get_style_text_font(page->body, 0);
        int32_t body_height = 3 * lv_font_get_line_height(font) +
            2 * lv_obj_get_style_text_line_space(page->body, 0);

        hide_detail_waiting_options(page);
        sv_detail_surface_set_hidden(page->current_marker, true);
        sv_detail_surface_set_hidden(page->current_spinner, true);
        sv_detail_surface_set_hidden(page->current_step, true);
        sv_detail_surface_set_hidden(page->content_divider, false);
        lv_obj_set_y(page->main_steps.root, content_start);
        lv_obj_set_y(page->content_divider, divider_y);
        lv_obj_set_pos(page->body, SV_DASHBOARD_LVGL_DETAIL_INNER_X, body_y);
        lv_obj_set_size(page->body, SV_DASHBOARD_LVGL_DETAIL_INNER_W,
                       body_height);
        lv_obj_set_style_text_color(page->body,
                                    lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
        set_reply_label(page, presentation.body);
        sv_detail_surface_set_hidden(page->body, false);
#ifdef SV_DETAIL_MARKDOWN_ENABLE
        if(page->markdown_body)
            lv_obj_add_flag(sv_md_view_object(page->markdown_body), LV_OBJ_FLAG_HIDDEN);
#endif
        page->main_content_height = body_y + body_height + 16;
        if(page->main_content_height < SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H)
            page->main_content_height = SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H;
        lv_obj_set_height(page->main_content, page->main_content_height);
        return;
    }

    sv_detail_surface_set_label_font(page->current_step,
                   page->config.current_step);
    lv_obj_set_pos(page->current_step, 70, 211);
    lv_obj_set_size(page->current_step, SV_DASHBOARD_LVGL_DETAIL_INNER_W - 50, 40);
    lv_obj_set_pos(page->body,
                   SV_DASHBOARD_LVGL_DETAIL_INNER_X,
                   264);
    lv_obj_set_size(page->body,
                    SV_DASHBOARD_LVGL_DETAIL_INNER_W,
                    200);
    int32_t content_start = SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y;
    lv_obj_set_y(page->main_steps.root, content_start);
    int32_t divider_y = show_steps ?
        content_start + steps_height + 20 : content_start + 2;
    int32_t marker_y = divider_y + 21;
    int32_t body_y = marker_y + 43;
    sv_detail_surface_set_hidden(page->content_divider, false);
    sv_detail_surface_set_hidden(page->current_step, false);
    sv_detail_surface_set_hidden(page->body, false);
    lv_obj_set_y(page->content_divider, divider_y);
    lv_obj_set_y(page->current_marker, marker_y);
    lv_obj_set_y(page->current_spinner, marker_y);
    lv_obj_set_y(page->current_step, marker_y - 2);
    lv_obj_set_y(page->body, body_y);
    bool use_figma_progress = task->state == SV_HOST_TASK_RUN;
    sv_detail_surface_set_hidden(page->current_marker, use_figma_progress);
    sv_detail_surface_set_hidden(page->current_spinner, !use_figma_progress);
    lv_obj_set_style_border_color(page->current_marker,
                                  sv_detail_surface_status_color(task->state), 0);
    lv_obj_set_style_shadow_color(page->current_marker,
                                  sv_detail_surface_status_color(task->state), 0);
    lv_obj_set_style_text_color(page->current_step,
                                sv_detail_surface_status_color(task->state), 0);
    sv_detail_surface_set_cached_label(page->current_step,
                     page->current_step_text,
                     sizeof(page->current_step_text),
                     presentation.current_step);
    set_reply_label(page, presentation.body);

    hide_detail_waiting_options(page);
    page->main_content_height = body_y + 250;
#ifdef SV_DETAIL_MARKDOWN_ENABLE
    if(task->state==SV_HOST_TASK_RUN && task->reply_text[0]!='\0') {
        int32_t reply_height=render_markdown_reply(page,presentation.body,body_y);
        if(reply_height>page->main_content_height)page->main_content_height=reply_height;
    }
#endif
    if(page->main_content_height <
       SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H) {
        page->main_content_height =
            SV_DASHBOARD_LVGL_DETAIL_VIEWPORT_H;
    }
    lv_obj_set_height(page->main_content,
                      page->main_content_height);
}

void sv_dashboard_lvgl_detail_main_format_host_hint(
    const sv_host_task_t *task,
    char *out,
    size_t capacity)
{
    if(out == NULL || capacity == 0U) return;
    const char *app = task != NULL && task->provider != SV_HOST_PROVIDER_UNKNOWN ?
        sv_app_provider_name(task->provider) : "your computer";
    snprintf(out, capacity, "Speak into %s · Left to return", app);
}

static lv_color_t host_dim_color(uint32_t normal_rgb, uint32_t dim_rgb, uint16_t dim_q16)
{
    return lv_color_hex(sv_dashboard_motion_lerp_rgb24(normal_rgb, dim_rgb, dim_q16));
}

void sv_dashboard_lvgl_detail_main_apply_host_dim(
    sv_dashboard_lvgl_detail_page_t *page,
    uint16_t dim_q16)
{
    if(page == NULL || page->viewport == NULL) return;
    /* Leave styles to the page motion unless the hint is or was showing. */
    if(dim_q16 == 0U && page->host_dim_q16 == 0U) return;
    page->host_dim_q16 = dim_q16;
    const bool waiting = page->waiting_header_fixed;
    /* Only the Waiting status word dims; Working, Ready and Idle keep their
     * status color so the session state stays readable. */
    const uint16_t title_dim_q16 = waiting ? dim_q16 : 0U;
    sv_dashboard_lvgl_text_roll_t *title = &page->working_section_header.title_roll;
    if(title->current != NULL && !title->active) {
        lv_obj_set_style_text_color(title->current, lv_color_hex(
            sv_dashboard_motion_lerp_rgb24(lv_color_to_u32(title->current_color) & 0xFFFFFFU,
                                           SV_DASHBOARD_LVGL_COLOR_HOST_DIM_ACCENT,
                                           title_dim_q16)), 0);
    }
    /* Non-Waiting Detail has no row colors in the approved design. A black
     * scrim fades the body to the Waiting text gray; the page motion owns
     * the body opacity, and the section header hint stays readable. */
    lv_opa_t scrim = waiting ? LV_OPA_TRANSP : (lv_opa_t)sv_dashboard_motion_lerp(
        LV_OPA_TRANSP, SV_DASHBOARD_LVGL_HOST_DIM_SCRIM_OPA, dim_q16);
    lv_obj_set_style_bg_opa(page->host_scrim, scrim, 0);
    sv_detail_surface_set_hidden(page->host_scrim, scrim == LV_OPA_TRANSP);
    if(!waiting) return;

    lv_obj_set_style_text_color(page->waiting_question, host_dim_color(
        SV_DASHBOARD_LVGL_COLOR_TEXT, SV_DASHBOARD_LVGL_COLOR_HOST_DIM_TEXT, dim_q16), 0);
    const int32_t row_width = sv_dashboard_motion_lerp(
        SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_W, SV_DASHBOARD_LVGL_HOST_FOCUS_ROW_W, dim_q16);
    for(uint8_t index = 0U; index < page->waiting_rendered_option_count &&
        index < SV_HOST_MAX_WAITING_ROWS; ++index) {
        lv_obj_t *container = page->waiting_option_container[index];
        lv_obj_t *checkbox = page->waiting_option_checkbox[index];
        const bool multi = lv_obj_get_style_border_width(checkbox, 0) > 0;
        lv_obj_set_width(container, row_width);
        lv_obj_set_style_bg_color(container, host_dim_color(
            SV_DASHBOARD_LVGL_COLOR_ROW, SV_DASHBOARD_LVGL_COLOR_HOST_DIM_ROW, dim_q16), 0);
        lv_obj_set_style_text_color(page->waiting_option[index], host_dim_color(
            SV_DASHBOARD_LVGL_COLOR_TEXT, SV_DASHBOARD_LVGL_COLOR_HOST_DIM_TEXT, dim_q16), 0);
        const lv_color_t accent = host_dim_color(
            SV_DASHBOARD_LVGL_COLOR_WAITING, SV_DASHBOARD_LVGL_COLOR_HOST_DIM_ACCENT, dim_q16);
        if(multi) {
            lv_obj_set_style_bg_color(checkbox, accent, 0);
            lv_obj_set_style_border_color(checkbox, host_dim_color(
                SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY, SV_DASHBOARD_LVGL_COLOR_HOST_DIM_ACCENT,
                dim_q16), 0);
        } else {
            lv_obj_set_style_text_color(page->waiting_option_key[index], accent, 0);
        }
    }
}
