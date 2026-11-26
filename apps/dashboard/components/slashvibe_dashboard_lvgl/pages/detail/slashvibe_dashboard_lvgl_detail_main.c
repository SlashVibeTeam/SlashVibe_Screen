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
                   SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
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

    lv_obj_set_pos(page->waiting_question,
                   SV_DASHBOARD_LVGL_DETAIL_INNER_X,
                   SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y);
    lv_obj_set_size(page->waiting_question,
                    SV_DASHBOARD_LVGL_DETAIL_INNER_W,
                    124);
    char heading[sizeof(page->waiting_question_text)];
    const char *question = task->waiting.question;
    if(task->waiting.question_type) {
        const char *hint = task->waiting.right_action == 1 ? "Move right for next question" : "Move right to submit";
        snprintf(heading, sizeof(heading), "%s\n%s", question, hint);
        question = heading;
    }
    sv_detail_surface_set_cached_label(page->waiting_question, page->waiting_question_text,
                                      sizeof(page->waiting_question_text), question);
    sv_detail_surface_set_hidden(page->waiting_question, false);

    int32_t next_y = SV_DASHBOARD_LVGL_DETAIL_WAITING_OPTION_Y;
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
        page->waiting_row_y[index] = next_y;
        lv_obj_set_y(container, next_y);
        lv_obj_set_y(page->waiting_option_glow[index].root, next_y);
        sv_detail_surface_set_cached_label(
            page->waiting_option_key[index],
            page->waiting_option_key_text[index],
            sizeof(page->waiting_option_key_text[index]),
            interaction && (interaction->checked_options & (1u << index)) ? "+" :
            sv_dashboard_lvgl_waiting_option_key(
                task->waiting.options[index].kind,
                index));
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
        const bool expanded = interaction && (interaction->checked_options & (1u << index)) &&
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
        int32_t height = 78;
        if(expanded) {
            lv_point_t measured;
            lv_text_get_size(&measured, line, lv_obj_get_style_text_font(label, 0),
                lv_obj_get_style_text_letter_space(label, 0), lv_obj_get_style_text_line_space(label, 0),
                654, LV_TEXT_FLAG_NONE);
            if(measured.y + 40 > height) height = measured.y + 40;
        }
        lv_obj_set_height(container, height);
        lv_obj_set_height(label, expanded ? height - 40 : 42);
        next_y += height + SV_DASHBOARD_LVGL_DETAIL_WAITING_OPTION_STEP - 78;
        bool selected =
            interaction != NULL && interaction->waiting_focus ==
                SV_DETAIL_WAITING_OPTIONS &&
            interaction->selected_option_index == index;
        sv_dashboard_lvgl_selection_glow_set_selected(
            &page->waiting_option_glow[index],
            selected);
        lv_obj_set_style_text_color(
            page->waiting_option[index],
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
        sv_detail_surface_set_hidden(container, false);
    }

    page->main_content_height = next_y + 24;
    lv_obj_set_height(page->main_content,
                      page->main_content_height);
}

void sv_dashboard_lvgl_detail_main_render(sv_dashboard_lvgl_detail_page_t *page,
                               const sv_host_task_t *task,
                               const sv_detail_interaction_t *interaction)
{
    sv_dashboard_lvgl_detail_presentation_t presentation;
    if(!sv_dashboard_lvgl_detail_present(task, &presentation)) return;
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
    lv_obj_set_y(page->working_section_header.root,
                 SV_DASHBOARD_LVGL_DETAIL_SECTION_HEADER_Y);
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

    if(waiting_without_options && task->waiting.question_type >= 3 && task->waiting.can_open_host_session) {
        render_detail_output_layout(page, "Move right to answer on Mac", task->waiting.question,
                                    480, SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y, true);
        return;
    }
    if(loading || (waiting_without_options && !waiting_has_body)) {
        sv_detail_surface_set_hidden(page->content_divider, true);
        sv_detail_surface_set_hidden(page->current_marker, true);
        sv_detail_surface_set_hidden(page->current_spinner, true);
        sv_detail_surface_set_hidden(page->current_step, true);
        sv_detail_surface_set_hidden(page->body, true);
        sv_detail_surface_set_hidden(page->waiting_question, true);
        for(uint8_t index = 0U;
            index < SV_HOST_MAX_WAITING_ROWS;
            ++index) {
            sv_detail_surface_set_hidden(page->waiting_option_container[index], true);
        }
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
                                    SV_DASHBOARD_LVGL_DETAIL_SECTION_BODY_Y,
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
    lv_obj_set_size(page->current_step, 682, 40);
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
