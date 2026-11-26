#include "slashvibe_dashboard_lvgl_provider_card.h"

#include <string.h>

#include "slashvibe_provider_assets.h"
#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

enum {
    PROVIDER_IMAGE_CENTER_X = 20,
    PROVIDER_TEXT_X = 48,
    PROVIDER_TEXT_H = 34,
    PROVIDER_TEXT_GAP = 10,
    PROVIDER_TEXT_PADDING = 2,
    PROVIDER_PRIMARY_NUMERIC_W = 88,
    PROVIDER_SECONDARY_NUMERIC_W = 68,
    PROVIDER_NUMERIC_SLOT_PAD = 2,
};

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static int32_t text_width(const lv_font_t *font, const char *text)
{
    lv_point_t size = {0};
    lv_text_get_size(&size,
                     text != NULL ? text : "",
                     font_or_default(font),
                     0,
                     0,
                     LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    return size.x;
}

static int32_t compact_content_width(
    const sv_dashboard_lvgl_provider_card_t *card,
    const lv_font_t *font)
{
    const char *parts[] = {
        card->name_text,
        card->value_text,
        card->support_primary_text,
        card->support_secondary_text,
    };
    int32_t width = 0;
    bool has_part = false;
    for(size_t index = 0U; index < sizeof(parts) / sizeof(parts[0]); ++index) {
        if(parts[index][0] == '\0') continue;
        if(has_part) width += PROVIDER_TEXT_GAP;
        width += text_width(font, parts[index]) + PROVIDER_TEXT_PADDING;
        has_part = true;
    }
    return width;
}

static const lv_font_t *compact_font(
    const sv_dashboard_lvgl_provider_card_t *card,
    int32_t available_width)
{
    const lv_font_t *normal = font_or_default(card->config.metric);
    if(compact_content_width(card, normal) <= available_width) return normal;
    return font_or_default(card->config.badge);
}

static lv_obj_t *create_label(lv_obj_t *parent,
                              const lv_font_t *font,
                              uint32_t color)
{
    lv_obj_t *label = sv_lvgl_create(
        parent, SV_LVGL_CREATE_LABEL);
    if(label == NULL) return NULL;
    lv_obj_remove_style_all(label);
    lv_obj_set_style_text_font(label, font_or_default(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
    lv_label_set_text(label, "");
    return label;
}

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0U) return;
    if(source == NULL) source = "";
    size_t length = strlen(source);
    if(length >= capacity) length = capacity - 1U;
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static int32_t numeric_prefix_width(const lv_font_t *font,
                                    const char *text,
                                    size_t length)
{
    char prefix[24];
    if(length >= sizeof(prefix)) length = sizeof(prefix) - 1U;
    memcpy(prefix, text, length);
    prefix[length] = '\0';
    return text_width(font, prefix);
}

static int32_t numeric_char_x(const sv_dashboard_lvgl_numeric_roll_t *roll,
                              const char *text,
                              size_t index)
{
    return roll->root != NULL ?
        numeric_prefix_width(roll->font, text, index) : 0;
}

static bool numeric_roll_create(sv_dashboard_lvgl_numeric_roll_t *roll,
                                lv_obj_t *parent,
                                const lv_font_t *font,
                                int32_t width,
                                int32_t height,
                                sv_dashboard_lvgl_numeric_value_role_t role)
{
    memset(roll, 0, sizeof(*roll));
    roll->font = font_or_default(font);
    roll->value_role = role;
    roll->color = lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT);
    roll->root = create_label(parent, roll->font,
                              SV_DASHBOARD_LVGL_COLOR_TEXT);
    if(roll->root == NULL) return false;
    lv_obj_set_size(roll->root, width, height);
    roll->base = roll->root;
    lv_obj_set_style_text_align(roll->base, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(roll->base, LV_LABEL_LONG_DOT);
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX;
        ++index) {
        sv_dashboard_lvgl_numeric_roll_slot_t *slot = &roll->slots[index];
        slot->mask = plain_object(roll->root);
        if(slot->mask == NULL) return false;
        lv_obj_set_style_bg_color(
            slot->mask, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_HEADER), 0);
        lv_obj_set_style_bg_opa(slot->mask, LV_OPA_COVER, 0);
        slot->outgoing = create_label(slot->mask, roll->font,
                                      SV_DASHBOARD_LVGL_COLOR_TEXT);
        slot->incoming = create_label(slot->mask, roll->font,
                                      SV_DASHBOARD_LVGL_COLOR_TEXT);
        if(slot->outgoing == NULL || slot->incoming == NULL) return false;
        lv_label_set_long_mode(slot->outgoing, LV_LABEL_LONG_CLIP);
        lv_label_set_long_mode(slot->incoming, LV_LABEL_LONG_CLIP);
        lv_obj_add_flag(slot->mask, LV_OBJ_FLAG_HIDDEN);
    }
    return true;
}

static void numeric_roll_set_color(sv_dashboard_lvgl_numeric_roll_t *roll,
                                   lv_color_t color)
{
    if(roll == NULL || roll->root == NULL) return;
    roll->color = color;
    lv_obj_set_style_text_color(roll->base, color, 0);
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX;
        ++index) {
        lv_obj_set_style_text_color(roll->slots[index].outgoing, color, 0);
        lv_obj_set_style_text_color(roll->slots[index].incoming, color, 0);
    }
}

static void numeric_roll_hide_slots(sv_dashboard_lvgl_numeric_roll_t *roll)
{
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX;
        ++index) {
        lv_obj_add_flag(roll->slots[index].mask, LV_OBJ_FLAG_HIDDEN);
    }
}

static void numeric_roll_commit_target(sv_dashboard_lvgl_numeric_roll_t *roll)
{
    copy_text(roll->current_text, sizeof(roll->current_text),
              roll->target_text);
    lv_label_set_text(roll->base, roll->current_text);
    numeric_roll_hide_slots(roll);
    roll->changed_slot_count = 0U;
    roll->phase_q16 = UINT16_MAX;
    roll->pending = false;
    roll->active = false;
}

static void numeric_roll_rebase_for_latest(
    sv_dashboard_lvgl_numeric_roll_t *roll)
{
    char presented[sizeof(roll->current_text)];
    const char *nearest = roll->phase_q16 >= UINT16_MAX / 2U ?
        roll->target_text : roll->current_text;
    copy_text(presented, sizeof(presented), nearest);
    copy_text(roll->current_text, sizeof(roll->current_text), presented);
    lv_label_set_text(roll->base, roll->current_text);
    numeric_roll_hide_slots(roll);
    roll->changed_slot_count = 0U;
    roll->phase_q16 = UINT16_MAX;
    roll->pending = false;
    roll->active = false;
}

static void numeric_roll_update(sv_dashboard_lvgl_numeric_roll_t *roll,
                                uint64_t token_id,
                                const char *text)
{
    if(roll == NULL || roll->root == NULL) return;
    if(text == NULL) text = "";
    if(!roll->identity_initialized || roll->token_id != token_id) {
        roll->token_id = token_id;
        roll->identity_initialized = true;
        copy_text(roll->target_text, sizeof(roll->target_text), text);
        numeric_roll_commit_target(roll);
        return;
    }
    if(strcmp(roll->target_text, text) == 0) return;
    if(roll->active) numeric_roll_rebase_for_latest(roll);
    copy_text(roll->target_text, sizeof(roll->target_text), text);
    roll->pending = strcmp(roll->current_text, roll->target_text) != 0;
}

typedef struct {
    int16_t old_index;
    int16_t new_index;
    int32_t sort_x;
} numeric_change_t;

static uint8_t digit_indexes(const char *text, int16_t *indexes, uint8_t cap)
{
    uint8_t count = 0U;
    if(text == NULL) return 0U;
    for(size_t index = 0U; text[index] != '\0'; ++index) {
        if(text[index] >= '0' && text[index] <= '9') {
            if(count < cap) indexes[count] = (int16_t)index;
            count++;
        }
    }
    return count > cap ? cap : count;
}

static void sort_numeric_changes(numeric_change_t *changes, uint8_t count)
{
    for(uint8_t index = 1U; index < count; ++index) {
        numeric_change_t value = changes[index];
        uint8_t destination = index;
        while(destination > 0U &&
              changes[destination - 1U].sort_x > value.sort_x) {
            changes[destination] = changes[destination - 1U];
            destination--;
        }
        changes[destination] = value;
    }
}

static void configure_numeric_slot(
    sv_dashboard_lvgl_numeric_roll_t *roll,
    sv_dashboard_lvgl_numeric_roll_slot_t *slot,
    const numeric_change_t *change)
{
    const int32_t height = lv_obj_get_height(roll->root);
    int32_t old_x = change->old_index >= 0 ?
        numeric_char_x(roll, roll->current_text,
                       (size_t)change->old_index) : change->sort_x;
    int32_t new_x = change->new_index >= 0 ?
        numeric_char_x(roll, roll->target_text,
                       (size_t)change->new_index) : change->sort_x;
    char old_text[2] = {'\0', '\0'};
    char new_text[2] = {'\0', '\0'};
    if(change->old_index >= 0) {
        old_text[0] = roll->current_text[change->old_index];
    }
    if(change->new_index >= 0) {
        new_text[0] = roll->target_text[change->new_index];
    }
    int32_t old_width = old_text[0] != '\0' ?
        text_width(roll->font, old_text) : 0;
    int32_t new_width = new_text[0] != '\0' ?
        text_width(roll->font, new_text) : 0;
    int32_t left = old_x < new_x ? old_x : new_x;
    int32_t right = old_x + old_width > new_x + new_width ?
        old_x + old_width : new_x + new_width;
    left -= PROVIDER_NUMERIC_SLOT_PAD;
    right += PROVIDER_NUMERIC_SLOT_PAD;
    if(left < 0) left = 0;
    if(right > lv_obj_get_width(roll->root)) {
        right = lv_obj_get_width(roll->root);
    }
    lv_obj_set_pos(slot->mask, left, 0);
    lv_obj_set_size(slot->mask, right - left, height);
    lv_obj_set_size(slot->outgoing, right - left, height);
    lv_obj_set_size(slot->incoming, right - left, height);
    slot->outgoing_x = old_x - left;
    slot->incoming_x = new_x - left;
    slot->outgoing_visible = old_text[0] != '\0';
    slot->incoming_visible = new_text[0] != '\0';
    lv_label_set_text(slot->outgoing, old_text);
    lv_label_set_text(slot->incoming, new_text);
    lv_obj_set_pos(slot->outgoing, slot->outgoing_x, 0);
    lv_obj_set_pos(slot->incoming, slot->incoming_x, -height);
    lv_obj_set_style_text_opa(slot->outgoing, LV_OPA_COVER, 0);
    lv_obj_set_style_text_opa(slot->incoming, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(slot->mask, LV_OBJ_FLAG_HIDDEN);
}

static bool numeric_roll_start(sv_dashboard_lvgl_numeric_roll_t *roll,
                               uint32_t now_ms,
                               uint8_t animated_node_budget)
{
    if(roll == NULL || !roll->pending || roll->active) return false;
    int16_t old_digits[24];
    int16_t new_digits[24];
    uint8_t old_count = digit_indexes(
        roll->current_text, old_digits, (uint8_t)(sizeof(old_digits) /
                                                   sizeof(old_digits[0])));
    uint8_t new_count = digit_indexes(
        roll->target_text, new_digits, (uint8_t)(sizeof(new_digits) /
                                                  sizeof(new_digits[0])));
    uint8_t pair_count = old_count > new_count ? old_count : new_count;
    numeric_change_t changes[24];
    uint8_t change_count = 0U;
    for(uint8_t ordinal = 0U; ordinal < pair_count; ++ordinal) {
        int16_t old_position = ordinal < old_count ?
            old_digits[old_count - 1U - ordinal] : -1;
        int16_t new_position = ordinal < new_count ?
            new_digits[new_count - 1U - ordinal] : -1;
        char old_digit = old_position >= 0 ?
            roll->current_text[old_position] : '\0';
        char new_digit = new_position >= 0 ?
            roll->target_text[new_position] : '\0';
        if(old_digit == new_digit) continue;
        int32_t sort_x = new_position >= 0 ?
            numeric_char_x(roll, roll->target_text, (size_t)new_position) :
            numeric_char_x(roll, roll->current_text, (size_t)old_position);
        changes[change_count++] = (numeric_change_t) {
            .old_index = old_position,
            .new_index = new_position,
            .sort_x = sort_x,
        };
    }
    uint8_t slot_budget = animated_node_budget / 2U;
    if(slot_budget > SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX) {
        slot_budget = SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX;
    }
    if(change_count == 0U || slot_budget == 0U) {
        numeric_roll_commit_target(roll);
        return false;
    }
    sort_numeric_changes(changes, change_count);
    roll->changed_slot_count = change_count < slot_budget ?
        change_count : slot_budget;
    lv_label_set_text(roll->base, roll->target_text);
    for(uint8_t index = 0U; index < roll->changed_slot_count; ++index) {
        configure_numeric_slot(roll, &roll->slots[index], &changes[index]);
    }
    for(uint8_t index = roll->changed_slot_count;
        index < SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX;
        ++index) {
        lv_obj_add_flag(roll->slots[index].mask, LV_OBJ_FLAG_HIDDEN);
    }
    roll->started_ms = now_ms;
    roll->generation++;
    roll->phase_q16 = 0U;
    roll->pending = false;
    roll->active = true;
    return true;
}

static uint32_t numeric_roll_total_ms(
    const sv_dashboard_lvgl_numeric_roll_t *roll)
{
    return SV_DASHBOARD_MOTION_NUMERIC_ROLL_MS +
        (uint32_t)(roll->changed_slot_count > 0U ?
            roll->changed_slot_count - 1U : 0U) *
        SV_DASHBOARD_MOTION_NUMERIC_STAGGER_MS;
}

static uint16_t numeric_roll_progress(
    const sv_dashboard_lvgl_numeric_roll_t *roll,
    uint32_t now_ms)
{
    if(roll == NULL || !roll->active) return UINT16_MAX;
    uint32_t elapsed = now_ms >= roll->started_ms ?
        now_ms - roll->started_ms : 0U;
    uint32_t total = numeric_roll_total_ms(roll);
    return elapsed >= total ? UINT16_MAX :
        (uint16_t)(((uint64_t)elapsed * UINT16_MAX) / total);
}

static int32_t numeric_slop(uint16_t linear)
{
    uint32_t bump = linear <= 32768U ?
        (uint32_t)linear * 2U : (uint32_t)(UINT16_MAX - linear) * 2U;
    return (int32_t)((bump * SV_DASHBOARD_MOTION_NUMERIC_SLOP_PX) /
                     UINT16_MAX);
}

static void numeric_roll_step(sv_dashboard_lvgl_numeric_roll_t *roll,
                              uint32_t now_ms)
{
    if(roll == NULL || !roll->active) return;
    roll->phase_q16 = numeric_roll_progress(roll, now_ms);
    bool any_active = false;
    int32_t height = lv_obj_get_height(roll->root);
    for(uint8_t index = 0U; index < roll->changed_slot_count; ++index) {
        sv_dashboard_lvgl_numeric_roll_slot_t *slot = &roll->slots[index];
        uint32_t start = roll->started_ms +
            (uint32_t)index * SV_DASHBOARD_MOTION_NUMERIC_STAGGER_MS;
        uint32_t elapsed = now_ms >= start ? now_ms - start : 0U;
        uint16_t linear = elapsed >= SV_DASHBOARD_MOTION_NUMERIC_ROLL_MS ?
            UINT16_MAX : (uint16_t)(((uint64_t)elapsed * UINT16_MAX) /
                SV_DASHBOARD_MOTION_NUMERIC_ROLL_MS);
        uint16_t eased = sv_dashboard_motion_ease_q16(
            SV_DASHBOARD_MOTION_EASE_OUT, linear);
        int32_t slop = numeric_slop(linear);
        if(linear < UINT16_MAX) any_active = true;
        if(slot->outgoing_visible) {
            lv_obj_set_pos(slot->outgoing, slot->outgoing_x,
                sv_dashboard_motion_lerp(0, height, eased) + slop);
            lv_obj_set_style_text_opa(slot->outgoing,
                (lv_opa_t)(LV_OPA_COVER -
                    (uint32_t)LV_OPA_COVER * eased / UINT16_MAX), 0);
        }
        if(slot->incoming_visible) {
            lv_obj_set_pos(slot->incoming, slot->incoming_x,
                sv_dashboard_motion_lerp(-height, 0, eased) - slop);
            lv_obj_set_style_text_opa(slot->incoming,
                (lv_opa_t)((uint32_t)LV_OPA_COVER * eased / UINT16_MAX), 0);
        }
    }
    if(!any_active) numeric_roll_commit_target(roll);
}

static bool cache_text(char *cache, size_t capacity, const char *text)
{
    if(cache == NULL || capacity == 0U) return false;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return false;
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    return true;
}

static void set_cached_label(lv_obj_t *label,
                             char *cache,
                             size_t capacity,
                             const char *text)
{
    if(label != NULL && cache_text(cache, capacity, text)) {
        lv_label_set_text(label, cache);
    }
}

static int32_t compact_x(uint8_t index)
{
    return index == 0U ? SV_DASHBOARD_LVGL_PROVIDER_LEFT_X :
                         SV_DASHBOARD_LVGL_PROVIDER_RIGHT_X;
}

static int32_t compact_y(uint8_t index)
{
    return index == 0U ? SV_DASHBOARD_LVGL_PROVIDER_LEFT_Y :
                         SV_DASHBOARD_LVGL_PROVIDER_RIGHT_Y;
}

static int32_t compact_width(uint8_t index)
{
    return index == 0U ? SV_DASHBOARD_LVGL_PROVIDER_LEFT_W :
                         SV_DASHBOARD_LVGL_PROVIDER_RIGHT_W;
}

static uint32_t status_color(sv_app_token_health_t health)
{
    switch(health) {
    case SV_APP_TOKEN_HEALTH_HOT:
    case SV_APP_TOKEN_HEALTH_ERROR:
        return SV_DASHBOARD_LVGL_COLOR_PROVIDER_HOT_TEXT;
    case SV_APP_TOKEN_HEALTH_SAFE:
        return SV_DASHBOARD_LVGL_COLOR_PROVIDER_SAFE_TEXT;
    case SV_APP_TOKEN_HEALTH_STALE:
        return SV_DASHBOARD_LVGL_COLOR_TEXT_TERTIARY;
    case SV_APP_TOKEN_HEALTH_UNKNOWN:
    default:
        return SV_DASHBOARD_LVGL_COLOR_TEXT;
    }
}

static void present_health_color(sv_dashboard_lvgl_provider_card_t *card,
                                 uint32_t color_rgb)
{
    if(card == NULL) return;
    card->health_color_rgb = color_rgb;
    numeric_roll_set_color(&card->primary_roll, lv_color_hex(color_rgb));
    numeric_roll_set_color(&card->secondary_roll, lv_color_hex(color_rgb));
}

static uint8_t health_color_node_count(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL) return 0U;
    uint8_t count = 0U;
    if(card->primary_roll.root != NULL &&
       !lv_obj_has_flag(card->primary_roll.root, LV_OBJ_FLAG_HIDDEN)) count++;
    if(card->secondary_roll.root != NULL &&
       !lv_obj_has_flag(card->secondary_roll.root, LV_OBJ_FLAG_HIDDEN)) count++;
    return count;
}

static void settle_health_color(sv_dashboard_lvgl_provider_card_t *card,
                                uint32_t color_rgb)
{
    if(card == NULL) return;
    card->health_color_from_rgb = color_rgb;
    card->health_color_to_rgb = color_rgb;
    card->health_color_phase_q16 = UINT16_MAX;
    card->health_color_pending = false;
    card->health_color_active = false;
    card->health_color_initialized = true;
    sv_dashboard_motion_track_set(&card->health_color_motion, UINT16_MAX);
    present_health_color(card, color_rgb);
}

static void sample_health_color(sv_dashboard_lvgl_provider_card_t *card,
                                uint32_t now_ms)
{
    if(card == NULL || !card->health_color_active) return;
    int32_t sampled = sv_dashboard_motion_track_sample(
        &card->health_color_motion, now_ms);
    if(sampled < 0) sampled = 0;
    if(sampled > UINT16_MAX) sampled = UINT16_MAX;
    card->health_color_phase_q16 = (uint16_t)sampled;
    uint16_t color_phase = sv_dashboard_motion_quantize_phase(
        card->health_color_phase_q16,
        SV_DASHBOARD_MOTION_RGB565_COLOR_STEPS);
    present_health_color(card, sv_dashboard_motion_lerp_rgb24(
        card->health_color_from_rgb,
        card->health_color_to_rgb,
        color_phase));
    if(!card->health_color_motion.active) {
        settle_health_color(card, card->health_color_to_rgb);
    }
}

static void update_health_color(sv_dashboard_lvgl_provider_card_t *card,
                                uint32_t target_rgb,
                                uint32_t now_ms,
                                bool settle)
{
    if(card == NULL) return;
    if(!card->health_color_initialized || settle) {
        settle_health_color(card, target_rgb);
        return;
    }
    if(card->health_color_active) {
        sample_health_color(card, now_ms);
        if(card->health_color_rgb == target_rgb) {
            settle_health_color(card, target_rgb);
            return;
        }
        card->health_color_from_rgb = card->health_color_rgb;
        card->health_color_to_rgb = target_rgb;
        card->health_color_generation++;
        card->health_color_phase_q16 = 0U;
        card->health_color_pending = false;
        sv_dashboard_motion_track_retarget(
            &card->health_color_motion, 0, UINT16_MAX, now_ms,
            SV_DASHBOARD_MOTION_NUMERIC_COLOR_MS,
            SV_DASHBOARD_MOTION_EASE_STANDARD, false);
        card->health_color_active = true;
        return;
    }
    card->health_color_to_rgb = target_rgb;
    card->health_color_pending = card->health_color_rgb != target_rgb;
}

static void layout_image(sv_dashboard_lvgl_provider_card_t *card)
{
    const sv_ui_provider_visual_t *visual =
        sv_ui_provider_visual(card->provider);
    int32_t width = visual != NULL && visual->width > 0U ? visual->width : 36;
    int32_t height = visual != NULL && visual->height > 0U ? visual->height : 36;
    int32_t optical_y = visual != NULL ? visual->optical_y : 0;
    lv_obj_set_pos(card->image,
                   PROVIDER_IMAGE_CENTER_X - width / 2,
                   sv_dashboard_lvgl_header_center_y(height) - compact_y(card->index) + optical_y);
    lv_obj_set_size(card->image, width, height);
}

static void render_image(sv_dashboard_lvgl_provider_card_t *card,
                         sv_host_provider_t provider)
{
    if(card->provider == provider) return;
    card->provider = provider;
    const sv_ui_provider_visual_t *visual = sv_ui_provider_visual(provider);
    if(visual == NULL || visual->image == NULL) {
        lv_obj_add_flag(card->image, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_image_set_src(card->image, visual->image);
    layout_image(card);
    lv_obj_clear_flag(card->image, LV_OBJ_FLAG_HIDDEN);
}

static void apply_health(sv_dashboard_lvgl_provider_card_t *card)
{
    /* Window labels identify the metric; health color belongs only to values. */
    lv_obj_set_style_text_color(card->name,
                                lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
    lv_obj_set_style_text_color(card->support_primary,
                                lv_color_hex(SV_DASHBOARD_LVGL_COLOR_TEXT), 0);
    settle_health_color(card, status_color(card->health));
}

static void layout_text_part(lv_obj_t *label,
                             const char *text,
                             const lv_font_t *font,
                             int32_t y,
                             int32_t *x)
{
    if(label == NULL || text == NULL || text[0] == '\0') {
        if(label != NULL) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const int32_t width = text_width(font, text) + PROVIDER_TEXT_PADDING;
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_pos(label, *x, y);
    lv_obj_set_size(label, width, PROVIDER_TEXT_H);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
    *x += width + PROVIDER_TEXT_GAP;
}

static void layout_numeric_part(sv_dashboard_lvgl_numeric_roll_t *roll,
                                const char *text,
                                const lv_font_t *font,
                                int32_t fixed_width,
                                int32_t y,
                                int32_t *x)
{
    if(roll == NULL || roll->root == NULL || text == NULL || text[0] == '\0') {
        if(roll != NULL && roll->root != NULL) {
            lv_obj_add_flag(roll->root, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    roll->font = font_or_default(font);
    lv_obj_set_style_text_font(roll->base, roll->font, 0);
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_MOTION_NUMERIC_CHANGED_SLOTS_MAX;
        ++index) {
        lv_obj_set_style_text_font(roll->slots[index].outgoing,
                                   roll->font, 0);
        lv_obj_set_style_text_font(roll->slots[index].incoming,
                                   roll->font, 0);
    }
    lv_obj_set_pos(roll->root, *x, y);
    lv_obj_set_size(roll->root, fixed_width, PROVIDER_TEXT_H);
    lv_obj_set_size(roll->base, fixed_width, PROVIDER_TEXT_H);
    lv_obj_clear_flag(roll->root, LV_OBJ_FLAG_HIDDEN);
    *x += text_width(font, text) + PROVIDER_TEXT_PADDING + PROVIDER_TEXT_GAP;
}

static void apply_layout(sv_dashboard_lvgl_provider_card_t *card)
{
    const sv_ui_provider_visual_t *visual =
        sv_ui_provider_visual(card->provider);
    bool has_image = visual != NULL && visual->image != NULL;
    layout_image(card);
    lv_obj_add_flag(card->status, LV_OBJ_FLAG_HIDDEN);
    int32_t x = has_image ? PROVIDER_TEXT_X : 0;
    const lv_font_t *font = compact_font(
        card, compact_width(card->index) - x);
    const int32_t y = sv_dashboard_lvgl_header_center_y(lv_font_get_line_height(font)) -
        compact_y(card->index);
    layout_text_part(card->name, card->name_text, font, y, &x);
    layout_numeric_part(&card->primary_roll, card->value_text, font,
                        PROVIDER_PRIMARY_NUMERIC_W, y, &x);
    layout_text_part(card->support_primary,
                     card->support_primary_text, font, y, &x);
    layout_numeric_part(&card->secondary_roll,
                        card->support_secondary_text, font,
                        PROVIDER_SECONDARY_NUMERIC_W, y, &x);
}

bool sv_dashboard_lvgl_provider_card_create(
    sv_dashboard_lvgl_provider_card_t *card,
    lv_obj_t *parent,
    uint8_t index,
    const sv_dashboard_lvgl_provider_card_config_t *config)
{
    if(card == NULL || parent == NULL || config == NULL || index >= 2U) {
        return false;
    }
    memset(card, 0, sizeof(*card));
    card->config = *config;
    card->index = index;
    card->provider = SV_HOST_PROVIDER_UNKNOWN;
    card->health = SV_APP_TOKEN_HEALTH_UNKNOWN;
    card->container = plain_object(parent);
    if(card->container == NULL) return false;
    lv_obj_set_pos(card->container, compact_x(index), compact_y(index));
    lv_obj_set_size(card->container, compact_width(index),
                    SV_DASHBOARD_LVGL_PROVIDER_H);
    lv_obj_set_style_bg_opa(card->container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(card->container, 0, 0);

    card->image = sv_lvgl_create(
        card->container, SV_LVGL_CREATE_IMAGE);
    if(card->image == NULL) return false;
    lv_obj_remove_style_all(card->image);
    lv_obj_set_size(card->image, 40, 40);
    lv_obj_set_pos(card->image, 0, 0);
    lv_image_set_inner_align(card->image, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_add_flag(card->image, LV_OBJ_FLAG_HIDDEN);

    card->name = create_label(card->container, config->metric,
                              SV_DASHBOARD_LVGL_COLOR_PROVIDER_NAME);
    card->status = create_label(card->container, config->badge,
                                SV_DASHBOARD_LVGL_COLOR_DONE);
    if(!numeric_roll_create(&card->primary_roll, card->container,
                            config->metric, PROVIDER_PRIMARY_NUMERIC_W,
                            PROVIDER_TEXT_H,
                            SV_DASHBOARD_LVGL_NUMERIC_VALUE_PRIMARY) ||
       !numeric_roll_create(&card->secondary_roll, card->container,
                            config->metric, PROVIDER_SECONDARY_NUMERIC_W,
                            PROVIDER_TEXT_H,
                            SV_DASHBOARD_LVGL_NUMERIC_VALUE_SECONDARY)) {
        return false;
    }
    card->value = card->primary_roll.root;
    card->support_primary = create_label(
        card->container, config->metric, SV_DASHBOARD_LVGL_COLOR_TEXT);
    card->support_secondary = card->secondary_roll.root;
    if(card->name == NULL || card->status == NULL || card->value == NULL ||
       card->support_primary == NULL || card->support_secondary == NULL) {
        return false;
    }
    lv_label_set_long_mode(card->name, LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(card->status, LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(card->support_primary, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(card->status, LV_OBJ_FLAG_HIDDEN);
    apply_layout(card);
    apply_health(card);
    sv_dashboard_motion_track_set(&card->x_motion, compact_x(index));
    sv_dashboard_motion_track_set(&card->y_motion, compact_y(index));
    sv_dashboard_motion_track_set(&card->width_motion, compact_width(index));
    sv_dashboard_motion_track_set(&card->height_motion,
                                  SV_DASHBOARD_LVGL_PROVIDER_H);
    card->presented_x = compact_x(index);
    card->presented_y = compact_y(index);
    card->presented_width = compact_width(index);
    card->presented_height = SV_DASHBOARD_LVGL_PROVIDER_H;
    card->presented_geometry_initialized = true;
    return true;
}

void sv_dashboard_lvgl_provider_card_render_at(
    sv_dashboard_lvgl_provider_card_t *card,
    const sv_dashboard_lvgl_provider_card_view_t *view,
    uint32_t now_ms)
{
    if(card == NULL || view == NULL || card->container == NULL) return;
    sv_host_provider_t previous_provider = card->provider;
    bool identity_changed = card->token_id != view->token_id;
    bool identity_initialized = card->primary_roll.identity_initialized;
    card->token_id = view->token_id;
    render_image(card, view->provider);
    if(identity_changed || card->health != view->health) {
        card->health = view->health;
        update_health_color(card, status_color(card->health), now_ms,
                            identity_changed || !identity_initialized ||
                                card->config.reduced_motion);
    }
    bool name_changed = cache_text(card->name_text,
                                   sizeof(card->name_text), view->name);
    if(name_changed) lv_label_set_text(card->name, card->name_text);
    set_cached_label(card->status, card->status_text,
                     sizeof(card->status_text), view->status);
    bool value_changed = cache_text(card->value_text,
                                    sizeof(card->value_text), view->value);
    if(value_changed || identity_changed ||
       !card->primary_roll.identity_initialized) {
        numeric_roll_update(&card->primary_roll, view->token_id,
                            card->value_text);
    }
    bool support_primary_changed = cache_text(
        card->support_primary_text, sizeof(card->support_primary_text),
        view->support_primary);
    bool support_secondary_changed = cache_text(
        card->support_secondary_text, sizeof(card->support_secondary_text),
        view->support_secondary);
    if(support_primary_changed) {
        lv_label_set_text(card->support_primary, card->support_primary_text);
    }
    if(support_secondary_changed || identity_changed ||
       !card->secondary_roll.identity_initialized) {
        numeric_roll_update(&card->secondary_roll, view->token_id,
                            card->support_secondary_text);
    }
    if(previous_provider != card->provider || name_changed || value_changed ||
       support_primary_changed || support_secondary_changed) {
        apply_layout(card);
    }
}

void sv_dashboard_lvgl_provider_card_render(
    sv_dashboard_lvgl_provider_card_t *card,
    const sv_dashboard_lvgl_provider_card_view_t *view)
{
    sv_dashboard_lvgl_provider_card_render_at(card, view, 0U);
    sv_dashboard_lvgl_provider_card_settle_feedback(card);
}

void sv_dashboard_lvgl_provider_card_set_expanded(
    sv_dashboard_lvgl_provider_card_t *card,
    bool expanded,
    uint32_t now_ms,
    bool animate)
{
    if(card == NULL || card->container == NULL) return;
    (void)expanded;
    (void)now_ms;
    (void)animate;
    card->expanded = false;
    apply_layout(card);
    sv_dashboard_motion_track_set(&card->x_motion, compact_x(card->index));
    sv_dashboard_motion_track_set(&card->y_motion, compact_y(card->index));
    sv_dashboard_motion_track_set(&card->width_motion,
                                  compact_width(card->index));
    sv_dashboard_motion_track_set(&card->height_motion,
                                  SV_DASHBOARD_LVGL_PROVIDER_H);
    sv_dashboard_lvgl_provider_card_step_motion(card, now_ms);
}

void sv_dashboard_lvgl_provider_card_step_motion(
    sv_dashboard_lvgl_provider_card_t *card,
    uint32_t now_ms)
{
    if(card == NULL || card->container == NULL) return;
    const int32_t x = sv_dashboard_motion_track_sample(&card->x_motion, now_ms);
    const int32_t y = sv_dashboard_motion_track_sample(&card->y_motion, now_ms);
    const int32_t width = sv_dashboard_motion_track_sample(
        &card->width_motion, now_ms);
    const int32_t height = sv_dashboard_motion_track_sample(
        &card->height_motion, now_ms);
    if(!card->presented_geometry_initialized ||
       card->presented_x != x || card->presented_y != y) {
        lv_obj_set_pos(card->container, x, y);
        card->presented_x = x;
        card->presented_y = y;
    }
    if(!card->presented_geometry_initialized ||
       card->presented_width != width || card->presented_height != height) {
        lv_obj_set_size(card->container, width, height);
        card->presented_width = width;
        card->presented_height = height;
    }
    card->presented_geometry_initialized = true;
}

void sv_dashboard_lvgl_provider_card_settle_motion(
    sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL || card->container == NULL) return;
    sv_dashboard_motion_track_set(&card->x_motion, card->x_motion.to);
    sv_dashboard_motion_track_set(&card->y_motion, card->y_motion.to);
    sv_dashboard_motion_track_set(&card->width_motion, card->width_motion.to);
    sv_dashboard_motion_track_set(&card->height_motion,
                                  card->height_motion.to);
    lv_obj_set_pos(card->container, card->x_motion.to, card->y_motion.to);
    lv_obj_set_size(card->container,
                    card->width_motion.to,
                    card->height_motion.to);
    card->presented_x = card->x_motion.to;
    card->presented_y = card->y_motion.to;
    card->presented_width = card->width_motion.to;
    card->presented_height = card->height_motion.to;
    card->presented_geometry_initialized = true;
}

bool sv_dashboard_lvgl_provider_card_motion_active(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    return card != NULL && (card->x_motion.active || card->y_motion.active ||
                            card->width_motion.active ||
                            card->height_motion.active);
}

bool sv_dashboard_lvgl_provider_card_feedback_active(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    return card != NULL &&
        (card->primary_roll.active || card->secondary_roll.active ||
         card->health_color_active);
}

bool sv_dashboard_lvgl_provider_card_feedback_pending(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    return card != NULL &&
        (card->primary_roll.pending || card->secondary_roll.pending ||
         card->health_color_pending);
}

bool sv_dashboard_lvgl_provider_card_start_feedback(
    sv_dashboard_lvgl_provider_card_t *card,
    sv_dashboard_lvgl_provider_feedback_kind_t kind,
    uint32_t now_ms,
    uint8_t animated_node_budget)
{
    if(card == NULL) return false;
    if(card->config.reduced_motion) {
        sv_dashboard_lvgl_provider_card_settle_feedback(card);
        return false;
    }
    if(kind == SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_HEALTH) {
        uint8_t node_count = health_color_node_count(card);
        if(!card->health_color_pending || card->health_color_active ||
           node_count == 0U || node_count > animated_node_budget) return false;
        card->health_color_from_rgb = card->health_color_rgb;
        card->health_color_phase_q16 = 0U;
        card->health_color_generation++;
        card->health_color_pending = false;
        sv_dashboard_motion_track_retarget(
            &card->health_color_motion, 0, UINT16_MAX, now_ms,
            SV_DASHBOARD_MOTION_NUMERIC_COLOR_MS,
            SV_DASHBOARD_MOTION_EASE_STANDARD, false);
        card->health_color_active = true;
        return true;
    }
    sv_dashboard_lvgl_numeric_roll_t *roll =
        kind == SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_SECONDARY ?
            &card->secondary_roll : &card->primary_roll;
    return numeric_roll_start(roll, now_ms, animated_node_budget);
}

void sv_dashboard_lvgl_provider_card_step_feedback(
    sv_dashboard_lvgl_provider_card_t *card,
    uint32_t now_ms)
{
    if(card == NULL) return;
    numeric_roll_step(&card->primary_roll, now_ms);
    numeric_roll_step(&card->secondary_roll, now_ms);
    sample_health_color(card, now_ms);
}

void sv_dashboard_lvgl_provider_card_settle_feedback(
    sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL) return;
    if(card->primary_roll.pending || card->primary_roll.active) {
        numeric_roll_commit_target(&card->primary_roll);
    }
    if(card->secondary_roll.pending || card->secondary_roll.active) {
        numeric_roll_commit_target(&card->secondary_roll);
    }
    if(card->health_color_pending || card->health_color_active) {
        settle_health_color(card, card->health_color_to_rgb);
    }
}

uint8_t sv_dashboard_lvgl_provider_card_feedback_animated_nodes(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL) return 0U;
    if(card->primary_roll.active) {
        return (uint8_t)(card->primary_roll.changed_slot_count * 2U);
    }
    if(card->secondary_roll.active) {
        return (uint8_t)(card->secondary_roll.changed_slot_count * 2U);
    }
    if(card->health_color_active) return health_color_node_count(card);
    return 0U;
}

const sv_dashboard_lvgl_numeric_roll_t *
sv_dashboard_lvgl_provider_card_active_feedback(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL) return NULL;
    if(card->primary_roll.active) return &card->primary_roll;
    if(card->secondary_roll.active) return &card->secondary_roll;
    return NULL;
}

sv_dashboard_lvgl_provider_feedback_kind_t
sv_dashboard_lvgl_provider_card_active_feedback_kind(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL) return SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_NONE;
    if(card->primary_roll.active) {
        return SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_PRIMARY;
    }
    if(card->secondary_roll.active) {
        return SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_SECONDARY;
    }
    if(card->health_color_active) {
        return SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_HEALTH;
    }
    return SV_DASHBOARD_LVGL_PROVIDER_FEEDBACK_NONE;
}

void sv_dashboard_lvgl_provider_card_move_foreground(
    sv_dashboard_lvgl_provider_card_t *card)
{
    if(card != NULL && card->container != NULL) {
        lv_obj_move_foreground(card->container);
    }
}

int32_t sv_dashboard_lvgl_provider_card_width(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    return card != NULL && card->container != NULL ?
        lv_obj_get_width(card->container) : 0;
}

int32_t sv_dashboard_lvgl_provider_card_height(
    const sv_dashboard_lvgl_provider_card_t *card)
{
    return card != NULL && card->container != NULL ?
        lv_obj_get_height(card->container) : 0;
}

void sv_dashboard_lvgl_provider_card_deinit(
    sv_dashboard_lvgl_provider_card_t *card)
{
    if(card == NULL) return;
    memset(card, 0, sizeof(*card));
}
