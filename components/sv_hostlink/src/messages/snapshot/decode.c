#include "slashvibe_hostlink_snapshot.h"
#include "sv_hostlink_fragments.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_utf8.h"

static const char *TAG = "slashvibe_hostlink";
static bool s_audio_session_active;
static uint32_t s_audio_session_started_ms;
static uint32_t s_audio_session_elapsed_seconds;

enum {
    SNAPSHOT_COMMON_HEADER_SIZE = 18,
    SNAPSHOT_V1_BOARD_HEADER_SIZE = 22,
    SNAPSHOT_V1_CARD_SIZE = 104,
    SNAPSHOT_V2_BOARD_HEADER_SIZE = 24,
    SNAPSHOT_V2_GROUP_HEADER_SIZE = 8,
    SNAPSHOT_V2_BASIC_V1_SIZE = 12,
    SNAPSHOT_V2_BASIC_V2_SIZE = 16,
    SNAPSHOT_TOKEN_ROW_SIZE = 20,
    SNAPSHOT_TOKEN_EXT_HEADER_SIZE = 8,
    SNAPSHOT_TOKEN_EXT_ROW_FIXED_SIZE = 78,
    SNAPSHOT_CRC_SIZE = 4,
    SNAPSHOT_VOICE_EXTENSION_HEADER_SIZE = 17,
};

static int64_t read_le_i64(const uint8_t *src)
{
    return (int64_t)slashvibe_hostlink_read_le64(src);
}

static void reset_audio_session_clock(void)
{
    s_audio_session_active = false;
    s_audio_session_started_ms = 0;
    s_audio_session_elapsed_seconds = 0;
}

static uint32_t audio_session_elapsed(uint8_t state, uint32_t now_ms)
{
    bool recording = state == 1U || state == 2U;
    if(recording && !s_audio_session_active) {
        s_audio_session_active = true;
        s_audio_session_started_ms = now_ms;
        s_audio_session_elapsed_seconds = 0;
    }
    if(s_audio_session_active) {
        s_audio_session_elapsed_seconds =
            (uint32_t)(now_ms - s_audio_session_started_ms) / 1000U;
        if(!recording) s_audio_session_active = false;
    }
    return s_audio_session_elapsed_seconds;
}

static void copy_fixed_utf8(char *dst, size_t dst_size, const uint8_t *src, size_t src_size)
{
    if(dst_size == 0) return;
    size_t len = 0;
    while(len < src_size && src[len] != 0) len++;
    if(len >= dst_size) len = dst_size - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static slashvibe_provider_t normalize_provider(uint8_t provider)
{
    return provider <= SLASHVIBE_PROVIDER_CODEX_APP ?
           (slashvibe_provider_t)provider : SLASHVIBE_PROVIDER_UNKNOWN;
}

static slashvibe_board_state_t normalize_board_state(uint8_t state)
{
    return state >= SLASHVIBE_BOARD_RUN && state <= SLASHVIBE_BOARD_ERROR ?
           (slashvibe_board_state_t)state : SLASHVIBE_BOARD_ERROR;
}

static void init_cards(slashvibe_cards_state_t *cards,
                       slashvibe_snapshot_mode_t mode,
                       uint8_t count,
                       uint8_t selected,
                       uint64_t sequence,
                       uint32_t now_ms)
{
    memset(cards, 0, sizeof(*cards));
    cards->has_cards = count > 0;
    cards->mode = mode;
    cards->count = count;
    cards->selected_index = count > 0 && selected < count ? selected : 0xFF;
    cards->snapshot_sequence = sequence;
    cards->last_update_ms = now_ms;
    cards->token_selected_index = 0xFF;
}

static bool parse_token_metrics_extension(const uint8_t *payload,
                                          uint32_t data_end,
                                          uint32_t offset,
                                          slashvibe_cards_state_t *cards,
                                          uint32_t *out_offset)
{
    if(offset + SNAPSHOT_TOKEN_EXT_HEADER_SIZE > data_end || payload[offset] != 0xF0) {
        return false;
    }
    uint16_t ext_len = slashvibe_hostlink_read_le16(payload + offset + 2);
    if(ext_len < SNAPSHOT_TOKEN_EXT_HEADER_SIZE || offset + ext_len > data_end) return false;
    if(payload[offset + 1] != 1) {
        *out_offset = offset + ext_len;
        return true;
    }

    uint8_t count = payload[offset + 6];
    if(count > SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS) return false;
    cards->token_flags = slashvibe_hostlink_read_le16(payload + offset + 4);
    cards->token_metric_count = 0;
    cards->token_selected_index = 0xFF;
    uint8_t selected_wire_index = payload[offset + 7];

    uint32_t row_offset = offset + SNAPSHOT_TOKEN_EXT_HEADER_SIZE;
    uint32_t ext_end = offset + ext_len;
    for(uint8_t i = 0; i < count; ++i) {
        if(row_offset + 2 > ext_end) return false;
        uint8_t row_len = payload[row_offset + 1];
        if(row_len < 2 || row_offset + row_len > ext_end) {
            return false;
        }
        if(payload[row_offset] != 1) {
            row_offset += row_len;
            continue;
        }
        if(row_len < SNAPSHOT_TOKEN_EXT_ROW_FIXED_SIZE) return false;

        const uint8_t *row = payload + row_offset;
        uint8_t name_len = row[74];
        uint8_t unit_len = row[75];
        uint8_t source_len = row[76];
        uint32_t text_len = (uint32_t)name_len + unit_len + source_len;
        if(name_len > SLASHVIBE_TOKEN_NAME_MAX || unit_len > SLASHVIBE_TOKEN_UNIT_MAX ||
           source_len > SLASHVIBE_TOKEN_SOURCE_MAX ||
           SNAPSHOT_TOKEN_EXT_ROW_FIXED_SIZE + text_len > row_len) {
            return false;
        }

        uint8_t metric_index = cards->token_metric_count;
        slashvibe_token_metric_t *metric = &cards->token_metrics[metric_index];
        metric->has_metric = true;
        metric->token_id = slashvibe_hostlink_read_le64(row + 2);
        metric->provider = normalize_provider(row[10]);
        metric->billing_kind = row[11] <= SLASHVIBE_TOKEN_BILLING_TOKEN_USAGE ?
                               (slashvibe_token_billing_kind_t)row[11] :
                               SLASHVIBE_TOKEN_BILLING_UNKNOWN;
        metric->health = row[12] <= SLASHVIBE_TOKEN_HEALTH_ERROR ?
                         (slashvibe_token_health_t)row[12] :
                         SLASHVIBE_TOKEN_HEALTH_UNKNOWN;
        metric->flags = row[13];
        metric->updated_at_ms = slashvibe_hostlink_read_le64(row + 14);
        metric->collapsed_milli = read_le_i64(row + 22);
        metric->primary_milli = read_le_i64(row + 30);
        metric->secondary_milli = read_le_i64(row + 38);
        metric->daily_limit_milli = read_le_i64(row + 46);
        metric->monthly_limit_milli = read_le_i64(row + 54);
        metric->reset_at_ms = slashvibe_hostlink_read_le64(row + 62);
        metric->window_seconds = slashvibe_hostlink_read_le32(row + 70);
        const uint8_t *text = row + SNAPSHOT_TOKEN_EXT_ROW_FIXED_SIZE;
        copy_fixed_utf8(metric->name, sizeof(metric->name), text, name_len);
        copy_fixed_utf8(metric->unit, sizeof(metric->unit), text + name_len, unit_len);
        copy_fixed_utf8(metric->source, sizeof(metric->source), text + name_len + unit_len, source_len);
        if(i == selected_wire_index) cards->token_selected_index = metric_index;
        cards->token_metric_count++;
        row_offset += row_len;
    }
    if(row_offset > ext_end) return false;
    *out_offset = ext_end;
    return true;
}

static bool parse_detail_part(const uint8_t *body,
                              uint32_t body_len,
                              slashvibe_card_state_t *card)
{
    enum {
        DETAIL_HEADER_SIZE = 24,
        DETAIL_OPTION_HEADER_SIZE = 10,
        DETAIL_KIND_CONTEXT_ONLY = 0,
        DETAIL_KIND_WAITING = 1,
        DETAIL_KIND_HOST_HANDOFF = 2,
    };
    if(body == NULL || card == NULL || body_len < DETAIL_HEADER_SIZE ||
       body[0] != 1 || body[1] > DETAIL_KIND_HOST_HANDOFF ||
       slashvibe_hostlink_read_le16(body + 22) != 0) {
        return false;
    }

    uint8_t detail_kind = body[1];
    uint8_t option_count = body[2];
    uint8_t context_count = body[3];
    uint64_t waiting_id = slashvibe_hostlink_read_le64(body + 4);
    uint64_t selected_option_id = slashvibe_hostlink_read_le64(body + 12);
    uint16_t question_len = slashvibe_hostlink_read_le16(body + 20);
    if(context_count > SLASHVIBE_HOSTLINK_DETAIL_CONTEXT_MAX ||
       question_len > SLASHVIBE_WAITING_QUESTION_MAX ||
       DETAIL_HEADER_SIZE + (uint32_t)question_len > body_len) {
        return false;
    }
    if(detail_kind == DETAIL_KIND_CONTEXT_ONLY ||
       detail_kind == DETAIL_KIND_HOST_HANDOFF) {
        if(option_count != 0 || waiting_id != 0 || selected_option_id != 0 || question_len != 0) {
            return false;
        }
    } else if(option_count < SLASHVIBE_HOSTLINK_MIN_WAITING_OPTIONS ||
              option_count > SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS ||
              waiting_id == 0 || question_len == 0 || body[DETAIL_HEADER_SIZE] == 0) {
        return false;
    }

    memset(&card->waiting, 0, sizeof(card->waiting));
    card->waiting.can_open_host_session =
        detail_kind == DETAIL_KIND_HOST_HANDOFF;
    card->detail_context_item_count = 0;
    memset(card->detail_context_items, 0, sizeof(card->detail_context_items));
    if(detail_kind == DETAIL_KIND_WAITING) {
        card->waiting.has_waiting = true;
        card->waiting.waiting_id = waiting_id;
        card->waiting.selected_option_id = selected_option_id;
        card->waiting.option_count = option_count;
        copy_fixed_utf8(card->waiting.question,
                        sizeof(card->waiting.question),
                        body + DETAIL_HEADER_SIZE,
                        question_len);
    }

    uint32_t offset = DETAIL_HEADER_SIZE + question_len;
    bool selected_found = selected_option_id == 0;
    for(uint8_t i = 0; i < option_count; ++i) {
        if(offset + DETAIL_OPTION_HEADER_SIZE > body_len) return false;
        uint64_t option_id = slashvibe_hostlink_read_le64(body + offset);
        uint8_t option_kind = body[offset + 8];
        uint8_t label_len = body[offset + 9];
        if(option_id == 0 || option_kind > SLASHVIBE_WAITING_OPTION_NAVIGATION_BACK || label_len == 0 ||
           label_len > SLASHVIBE_WAITING_OPTION_LABEL_MAX ||
           offset + DETAIL_OPTION_HEADER_SIZE + (uint32_t)label_len > body_len ||
           body[offset + DETAIL_OPTION_HEADER_SIZE] == 0) {
            return false;
        }
        for(uint8_t prior = 0; prior < i; ++prior) {
            if(card->waiting.options[prior].option_id == option_id) return false;
        }
        slashvibe_waiting_option_t *option = &card->waiting.options[i];
        option->option_id = option_id;
        option->kind = (slashvibe_waiting_option_kind_t)option_kind;
        copy_fixed_utf8(option->label,
                        sizeof(option->label),
                        body + offset + DETAIL_OPTION_HEADER_SIZE,
                        label_len);
        if(option_id == selected_option_id) selected_found = true;
        offset += DETAIL_OPTION_HEADER_SIZE + label_len;
    }
    if(!selected_found) return false;

    for(uint8_t i = 0; i < context_count; ++i) {
        if(offset + 2U > body_len) return false;
        uint16_t item_len = slashvibe_hostlink_read_le16(body + offset);
        offset += 2U;
        if(item_len == 0 || item_len > SLASHVIBE_DETAIL_CONTEXT_ITEM_MAX ||
           offset + item_len > body_len || body[offset] == 0) {
            return false;
        }
        copy_fixed_utf8(card->detail_context_items[i],
                        sizeof(card->detail_context_items[i]),
                        body + offset,
                        item_len);
        card->detail_context_item_count++;
        offset += item_len;
    }
    return offset == body_len;
}

static void set_blank_snapshot(slashvibe_card_state_t *selected_card,
                               slashvibe_cards_state_t *cards,
                               slashvibe_snapshot_mode_t mode,
                               uint64_t sequence,
                               uint32_t now_ms)
{
    memset(selected_card, 0, sizeof(*selected_card));
    selected_card->snapshot_sequence = sequence;
    selected_card->last_update_ms = now_ms;
    init_cards(cards, mode, 0, 0xFF, sequence, now_ms);
}

static void set_single_card_snapshot(slashvibe_card_state_t *selected_card,
                                     slashvibe_cards_state_t *cards,
                                     slashvibe_snapshot_mode_t mode,
                                     uint64_t sequence,
                                     uint32_t now_ms,
                                     slashvibe_provider_t provider,
                                     slashvibe_board_state_t state,
                                     const char *title,
                                     const char *progress)
{
    init_cards(cards, mode, 1, 0, sequence, now_ms);
    slashvibe_card_state_t *card = &cards->cards[0];
    card->has_card = true;
    card->provider = provider;
    card->board_state = state;
    card->snapshot_sequence = sequence;
    card->last_update_ms = now_ms;
    snprintf(card->title, sizeof(card->title), "%s", title != NULL ? title : "");
    snprintf(card->progress_text, sizeof(card->progress_text), "%s", progress != NULL ? progress : "");
    *selected_card = *card;
}

static bool parse_multi_task_board(const uint8_t *payload,
                                uint32_t len,
                                uint64_t sequence,
                                uint32_t now_ms,
                                slashvibe_card_state_t *selected_card,
                                slashvibe_cards_state_t *cards)
{
    if(len < SNAPSHOT_V2_BOARD_HEADER_SIZE + SNAPSHOT_CRC_SIZE || payload[18] != 2) return false;
    uint8_t count = payload[19];
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS) return false;
    if(count == 0) {
        set_blank_snapshot(selected_card, cards, SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD, sequence, now_ms);
        return true;
    }
    init_cards(cards, SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD, count, payload[21], sequence, now_ms);
    if(cards->selected_index == 0xFF) cards->selected_index = 0;

    uint32_t offset = SNAPSHOT_V2_BOARD_HEADER_SIZE;
    uint8_t basic_seen = 0;
    uint8_t detail_seen = 0;
    const uint32_t data_end = len - SNAPSHOT_CRC_SIZE;
    while(offset < data_end) {
        if(payload[0] >= 3 && payload[offset] == 0xF0) {
            if(!parse_token_metrics_extension(payload, data_end, offset, cards, &offset)) return false;
            continue;
        }
        if(offset + SNAPSHOT_V2_GROUP_HEADER_SIZE > len - SNAPSHOT_CRC_SIZE) return false;
        uint16_t group_len = slashvibe_hostlink_read_le16(payload + offset + 4);
        uint8_t group_version = payload[offset];
        uint8_t card_index = payload[offset + 1];
        uint8_t group_part = payload[offset + 2];
        if(card_index >= count || group_len < SNAPSHOT_V2_GROUP_HEADER_SIZE ||
           offset + group_len > len - SNAPSHOT_CRC_SIZE) return false;
        slashvibe_card_state_t *card = &cards->cards[card_index];
        const uint8_t *body = payload + offset + SNAPSHOT_V2_GROUP_HEADER_SIZE;
        uint32_t body_len = group_len - SNAPSHOT_V2_GROUP_HEADER_SIZE;

        if(group_part == 1) {
            if(body_len < 12) return false;
            card->task_id = slashvibe_hostlink_read_le64(body);
            offset += group_len;
            continue;
        }
        if(group_part == 2) {
            if(payload[0] != 4 || group_version != 4 ||
               (detail_seen & (uint8_t)(1U << card_index)) != 0 ||
               !parse_detail_part(body, body_len, card)) return false;
            detail_seen |= (uint8_t)(1U << card_index);
            offset += group_len;
            continue;
        }
        /* Optional parts are independently length-delimited. A future Mac
           projection must not invalidate the baseline task board. */
        if(group_part != 0) {
            offset += group_len;
            continue;
        }

        uint32_t basic_size = group_version == 1 ? SNAPSHOT_V2_BASIC_V1_SIZE :
                              group_version == 2 ? SNAPSHOT_V2_BASIC_V2_SIZE : 0;
        if(basic_size == 0 || body_len < basic_size) return false;
        const uint8_t *basic = body;
        uint16_t title_len = slashvibe_hostlink_read_le16(basic + 8);
        uint16_t progress_len = slashvibe_hostlink_read_le16(basic + 10);
        uint16_t prompt_len = group_version == 2 ? slashvibe_hostlink_read_le16(basic + 12) : 0;
        uint16_t reply_len = group_version == 2 ? slashvibe_hostlink_read_le16(basic + 14) : 0;
        if(SNAPSHOT_V2_GROUP_HEADER_SIZE + basic_size + title_len + progress_len + prompt_len + reply_len > group_len) {
            return false;
        }
        card->has_card = true;
        card->provider = normalize_provider(basic[0]);
        card->board_state = normalize_board_state(basic[1]);
        card->elapsed_seconds = slashvibe_hostlink_read_le32(basic + 4);
        card->snapshot_sequence = sequence;
        card->last_update_ms = now_ms;
        const uint8_t *text = basic + basic_size;
        copy_fixed_utf8(card->title, sizeof(card->title), text, title_len);
        copy_fixed_utf8(card->progress_text, sizeof(card->progress_text),
                        text + title_len, progress_len);
        copy_fixed_utf8(card->prompt_text, sizeof(card->prompt_text),
                        text + title_len + progress_len, prompt_len);
        copy_fixed_utf8(card->reply_text, SV_REPLY_LEGACY_MAX + 1U,
                        text + title_len + progress_len + prompt_len, reply_len);
        basic_seen |= (uint8_t)(1U << card_index);
        offset += group_len;
    }
    if(basic_seen != (uint8_t)((1U << count) - 1U) || offset != data_end) return false;
    *selected_card = cards->cards[cards->selected_index];
    return true;
}

static bool parse_v1_task_board(const uint8_t *payload,
                                uint32_t len,
                                uint64_t sequence,
                                uint32_t now_ms,
                                slashvibe_card_state_t *selected_card,
                                slashvibe_cards_state_t *cards)
{
    uint8_t count = payload[18];
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS ||
       len < SNAPSHOT_V1_BOARD_HEADER_SIZE + ((uint32_t)count * SNAPSHOT_V1_CARD_SIZE) + SNAPSHOT_CRC_SIZE) {
        return false;
    }
    if(count == 0) {
        set_blank_snapshot(selected_card, cards, SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD, sequence, now_ms);
        return true;
    }
    init_cards(cards, SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD, count, payload[20], sequence, now_ms);
    if(cards->selected_index == 0xFF) cards->selected_index = 0;
    for(uint8_t i = 0; i < count; ++i) {
        const uint8_t *src = payload + SNAPSHOT_V1_BOARD_HEADER_SIZE + ((uint32_t)i * SNAPSHOT_V1_CARD_SIZE);
        slashvibe_card_state_t *card = &cards->cards[i];
        card->has_card = true;
        card->provider = normalize_provider(src[0]);
        card->board_state = normalize_board_state(src[1]);
        card->elapsed_seconds = slashvibe_hostlink_read_le32(src + 4);
        card->snapshot_sequence = sequence;
        card->last_update_ms = now_ms;
        copy_fixed_utf8(card->title, sizeof(card->title), src + 8, 32);
        copy_fixed_utf8(card->progress_text, sizeof(card->progress_text), src + 40, 64);
    }
    *selected_card = cards->cards[cards->selected_index];
    return true;
}

static bool parse_token_audit(const uint8_t *payload,
                              uint32_t len,
                              uint64_t sequence,
                              uint32_t now_ms,
                              slashvibe_card_state_t *selected_card,
                              slashvibe_cards_state_t *cards)
{
    if(len < SNAPSHOT_COMMON_HEADER_SIZE + 4 + SNAPSHOT_CRC_SIZE) return false;
    uint8_t count = payload[18];
    if(count > SLASHVIBE_HOSTLINK_MAX_CARDS ||
       len < SNAPSHOT_COMMON_HEADER_SIZE + 4 + ((uint32_t)count * SNAPSHOT_TOKEN_ROW_SIZE) + SNAPSHOT_CRC_SIZE) {
        return false;
    }
    if(count == 0) {
        set_blank_snapshot(selected_card, cards, SLASHVIBE_SNAPSHOT_MODE_TOKEN_AUDIT, sequence, now_ms);
        return true;
    }
    init_cards(cards, SLASHVIBE_SNAPSHOT_MODE_TOKEN_AUDIT, count, payload[19], sequence, now_ms);
    if(cards->selected_index == 0xFF) cards->selected_index = 0;
    for(uint8_t i = 0; i < count; ++i) {
        const uint8_t *row = payload + SNAPSHOT_COMMON_HEADER_SIZE + 4 + ((uint32_t)i * SNAPSHOT_TOKEN_ROW_SIZE);
        uint32_t session_used = slashvibe_hostlink_read_le32(row + 4);
        uint32_t session_limit = slashvibe_hostlink_read_le32(row + 8);
        uint32_t day_used = slashvibe_hostlink_read_le32(row + 12);
        uint32_t day_limit = slashvibe_hostlink_read_le32(row + 16);
        slashvibe_card_state_t *card = &cards->cards[i];
        card->has_card = true;
        card->provider = normalize_provider(row[0]);
        card->board_state = row[1] == 3 ? SLASHVIBE_BOARD_ERROR : SLASHVIBE_BOARD_CHECK;
        card->snapshot_sequence = sequence;
        card->last_update_ms = now_ms;
        snprintf(card->title, sizeof(card->title), "%s", slashvibe_provider_name(card->provider));
        snprintf(card->progress_text, sizeof(card->progress_text), "session %lu/%lu day %lu/%lu",
                 (unsigned long)session_used,
                 (unsigned long)session_limit,
                 (unsigned long)day_used,
                 (unsigned long)day_limit);
        if(i < SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS) {
            slashvibe_token_metric_t *metric = &cards->token_metrics[cards->token_metric_count++];
            metric->has_metric = true;
            metric->token_id = ((uint64_t)card->provider << 32) | (uint64_t)(i + 1U);
            metric->provider = card->provider;
            metric->billing_kind = SLASHVIBE_TOKEN_BILLING_TOKEN_USAGE;
            metric->health = row[1] == 3 ? SLASHVIBE_TOKEN_HEALTH_ERROR : SLASHVIBE_TOKEN_HEALTH_SAFE;
            metric->updated_at_ms = now_ms;
            metric->primary_milli = session_limit > 0 ?
                                    ((int64_t)session_used * 100000) / session_limit : 0;
            metric->collapsed_milli = metric->primary_milli;
            metric->secondary_milli = day_limit > 0 ?
                                      ((int64_t)day_used * 100000) / day_limit : 0;
            metric->daily_limit_milli = (int64_t)session_limit * 1000;
            metric->monthly_limit_milli = (int64_t)day_limit * 1000;
            metric->window_seconds = 86400;
            snprintf(metric->name, sizeof(metric->name), "%s", card->title);
            snprintf(metric->unit, sizeof(metric->unit), "%%");
            snprintf(metric->source, sizeof(metric->source), "Legacy Token Audit");
        }
    }
    cards->token_selected_index = cards->token_metric_count > 0 ? 0 : 0xFF;
    *selected_card = cards->cards[cards->selected_index];
    return true;
}

bool slashvibe_hostlink_snapshot_parse_payload(const uint8_t *payload,
                                               uint32_t len,
                                               uint64_t frame_sequence,
                                               uint32_t now_ms,
                                               slashvibe_card_state_t *selected_card,
                                               slashvibe_cards_state_t *cards)
{
    sv_hostlink_message_t message = {.data = payload, .size = len, .sequence = frame_sequence};
    return sv_hostlink_verify_snapshot(&message) == SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK &&
           slashvibe_hostlink_snapshot_decode_body(payload, len, frame_sequence, now_ms, selected_card, cards);
}

bool slashvibe_hostlink_snapshot_decode_body(const uint8_t *payload,
                                               uint32_t len,
                                               uint64_t frame_sequence,
                                               uint32_t now_ms,
                                               slashvibe_card_state_t *selected_card,
                                               slashvibe_cards_state_t *cards)
{
    if(payload == NULL || selected_card == NULL || cards == NULL ||
       len < SNAPSHOT_COMMON_HEADER_SIZE + SNAPSHOT_CRC_SIZE) return false;

    uint8_t version = payload[0];
    uint8_t mode = payload[1];
    uint64_t sequence = slashvibe_hostlink_read_le64(payload + 2);
    if(sequence == 0 || frame_sequence == 0 || sequence != frame_sequence) return false;
    if(version != 1 && version != 2 && version != 3 && version != 4) return false;
    switch(mode) {
    case SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD:
        return version >= 2 ?
               parse_multi_task_board(payload, len, sequence, now_ms, selected_card, cards) :
               parse_v1_task_board(payload, len, sequence, now_ms, selected_card, cards);
    case SLASHVIBE_SNAPSHOT_MODE_AUDIO_WAVEFORM: {
        if(version != 1U) return false;
        if(len < SNAPSHOT_COMMON_HEADER_SIZE + 4 + SNAPSHOT_CRC_SIZE) return false;
        uint8_t bar_count = payload[SNAPSHOT_COMMON_HEADER_SIZE];
        uint8_t base_phase = payload[SNAPSHOT_COMMON_HEADER_SIZE + 2U];
        if(bar_count > 32U ||
           base_phase > SLASHVIBE_VOICE_PHASE_SUBMITTING ||
           payload[SNAPSHOT_COMMON_HEADER_SIZE + 3U] != 0U) {
            return false;
        }
        uint32_t data_end = len - SNAPSHOT_CRC_SIZE;
        uint32_t extension_offset = SNAPSHOT_COMMON_HEADER_SIZE + 4U + bar_count;
        if(extension_offset > data_end) return false;

        slashvibe_voice_overlay_state_t next_voice;
        memset(&next_voice, 0, sizeof(next_voice));
        next_voice.phase = (slashvibe_voice_phase_t)base_phase;
        next_voice.present = next_voice.phase != SLASHVIBE_VOICE_PHASE_NONE;
        next_voice.provider = SLASHVIBE_PROVIDER_UNKNOWN;
        next_voice.snapshot_sequence = sequence;
        next_voice.last_update_ms = now_ms;
        if(extension_offset < data_end) {
            if(extension_offset + SNAPSHOT_VOICE_EXTENSION_HEADER_SIZE > data_end) {
                return false;
            }
            const uint8_t *extension = payload + extension_offset;
            bool legacy_extension = memcmp(extension, "SVV1", 4U) == 0;
            if(!legacy_extension && memcmp(extension, "SVO1", 4U) != 0) return false;
            uint8_t title_len = extension[14];
            uint16_t transcript_len = slashvibe_hostlink_read_le16(extension + 15U);
            uint32_t extension_len = SNAPSHOT_VOICE_EXTENSION_HEADER_SIZE +
                                     (uint32_t)title_len + transcript_len;
            if(title_len > 95U || transcript_len > SLASHVIBE_VOICE_TRANSCRIPT_MAX ||
               extension_offset + extension_len != data_end ||
               extension[13] > SLASHVIBE_VOICE_PHASE_SUBMITTING ||
               extension[13] != base_phase) return false;
            next_voice.target_task_id = slashvibe_hostlink_read_le64(extension + 4U);
            if(legacy_extension && next_voice.target_task_id == 0U) return false;
            next_voice.provider = normalize_provider(extension[12]);
            char ignored_title[96];
            if(sv_utf8_copy(ignored_title,
                            sizeof(ignored_title),
                            extension + SNAPSHOT_VOICE_EXTENSION_HEADER_SIZE,
                            title_len) != title_len ||
               sv_utf8_copy(next_voice.transcript,
                            sizeof(next_voice.transcript),
                            extension + SNAPSHOT_VOICE_EXTENSION_HEADER_SIZE + title_len,
                            transcript_len) != transcript_len) {
                return false;
            }
        }
        next_voice.elapsed_seconds = audio_session_elapsed(base_phase, now_ms);
        if(!next_voice.present) reset_audio_session_clock();
        set_blank_snapshot(selected_card, cards,
                           SLASHVIBE_SNAPSHOT_MODE_AUDIO_WAVEFORM,
                           sequence, now_ms);
        cards->voice_overlay = next_voice;
        return true;
    }
    case SLASHVIBE_SNAPSHOT_MODE_BLANK:
        set_blank_snapshot(selected_card, cards, SLASHVIBE_SNAPSHOT_MODE_BLANK, sequence, now_ms);
        return true;
    case SLASHVIBE_SNAPSHOT_MODE_TOKEN_AUDIT:
        return parse_token_audit(payload, len, sequence, now_ms, selected_card, cards);
    case SLASHVIBE_SNAPSHOT_MODE_BOOTING:
    case SLASHVIBE_SNAPSHOT_MODE_ERROR:
    case SLASHVIBE_SNAPSHOT_MODE_FAULT:
    case SLASHVIBE_SNAPSHOT_MODE_RECOVERY: {
        if(len < SNAPSHOT_COMMON_HEADER_SIZE + 4 + 32 + 64 + SNAPSHOT_CRC_SIZE) return false;
        char title[33];
        char detail[65];
        copy_fixed_utf8(title, sizeof(title), payload + SNAPSHOT_COMMON_HEADER_SIZE + 4, 32);
        copy_fixed_utf8(detail, sizeof(detail), payload + SNAPSHOT_COMMON_HEADER_SIZE + 36, 64);
        set_single_card_snapshot(selected_card, cards, (slashvibe_snapshot_mode_t)mode,
                                 sequence, now_ms, SLASHVIBE_PROVIDER_UNKNOWN,
                                 mode == SLASHVIBE_SNAPSHOT_MODE_BOOTING || mode == SLASHVIBE_SNAPSHOT_MODE_RECOVERY ?
                                 SLASHVIBE_BOARD_CHECK : SLASHVIBE_BOARD_ERROR,
                                 title, detail);
        return true;
    }
    default:
        ESP_LOGW(TAG, "Unsupported snapshot mode: %u", mode);
        return false;
    }
}
