#include "slashvibe_token_metric_presentation.h"

#include <stdio.h>
#include <string.h>

enum {
    TOKEN_METRIC_FLAG_HAS_DAILY_LIMIT = 1U << 1,
    TOKEN_METRIC_FLAG_HAS_MONTHLY_LIMIT = 1U << 2,
};

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0U) return;
    if(source == NULL) source = "";
    size_t length = strlen(source);
    if(length >= capacity) length = capacity - 1U;
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static void format_decimal_milli(char *destination,
                                 size_t capacity,
                                 int64_t milli)
{
    if(destination == NULL || capacity == 0U) return;
    if(milli < 0) {
        copy_text(destination, capacity, "--");
        return;
    }
    uint64_t value = (uint64_t)milli;
    uint64_t whole = value / 1000U;
    uint64_t fraction = value % 1000U;
    if(fraction == 0U) {
        (void)snprintf(destination, capacity, "%llu",
                       (unsigned long long)whole);
    } else if(fraction % 100U == 0U) {
        (void)snprintf(destination, capacity, "%llu.%llu",
                       (unsigned long long)whole,
                       (unsigned long long)(fraction / 100U));
    } else {
        (void)snprintf(destination, capacity, "%llu.%02llu",
                       (unsigned long long)whole,
                       (unsigned long long)((fraction + 5U) / 10U));
    }
}

static void format_count(char *destination, size_t capacity, int64_t milli)
{
    static const struct {
        uint64_t scale;
        const char *suffix;
    } units[] = {
        {UINT64_C(1), ""},
        {UINT64_C(1000), "K"},
        {UINT64_C(1000000), "M"},
        {UINT64_C(1000000000), "B"},
        {UINT64_C(1000000000000), "T"},
        {UINT64_C(1000000000000000), "Q"},
    };
    uint64_t value = milli > 0 ? (uint64_t)milli / 1000U : 0U;
    size_t unit = 0U;
    while(unit + 1U < sizeof(units) / sizeof(units[0]) &&
          value >= units[unit + 1U].scale) {
        unit++;
    }
    if(unit == 0U) {
        (void)snprintf(destination, capacity, "%llu",
                       (unsigned long long)value);
        return;
    }
    uint64_t whole = value / units[unit].scale;
    uint64_t tenth = ((value % units[unit].scale) * 10U +
                      units[unit].scale / 2U) / units[unit].scale;
    if(tenth == 10U) {
        whole++;
        tenth = 0U;
    }
    if(whole < 100U && tenth != 0U) {
        (void)snprintf(destination, capacity, "%llu.%llu%s",
                       (unsigned long long)whole,
                       (unsigned long long)tenth,
                       units[unit].suffix);
    } else {
        (void)snprintf(destination, capacity, "%llu%s",
                       (unsigned long long)whole,
                       units[unit].suffix);
    }
}

static void format_metric_value(char *destination,
                                size_t capacity,
                                const sv_app_metric_t *metric,
                                int64_t milli)
{
    char number[17];
    if(milli < 0) {
        copy_text(destination, capacity, "--");
        return;
    }
    if(metric->billing_kind == SV_APP_TOKEN_BILLING_SUBSCRIPTION &&
       strcmp(metric->unit, "%") == 0 && milli > 100000) {
        milli = 100000;
    }
    if(metric->billing_kind == SV_APP_TOKEN_BILLING_TOKEN_USAGE) {
        format_count(destination, capacity, milli);
        return;
    }
    if(metric->billing_kind == SV_APP_TOKEN_BILLING_API_COST &&
       milli >= INT64_C(1000000)) {
        format_count(number, sizeof(number), milli);
    } else {
        format_decimal_milli(number, sizeof(number), milli);
    }
    if(strcmp(number, "--") == 0) {
        copy_text(destination, capacity, number);
    } else if(metric->unit[0] == '$' ||
              (unsigned char)metric->unit[0] >= 0xC2U) {
        (void)snprintf(destination, capacity, "%s%s", metric->unit, number);
    } else {
        (void)snprintf(destination, capacity, "%s%s", number, metric->unit);
    }
}

static void format_window(char *destination,
                          size_t capacity,
                          uint32_t window_seconds)
{
    if(window_seconds == 86400U) {
        copy_text(destination, capacity, "24H");
    } else if(window_seconds > 86400U && window_seconds % 86400U == 0U) {
        (void)snprintf(destination, capacity, "%luD",
                       (unsigned long)(window_seconds / 86400U));
    } else if(window_seconds >= 3600U && window_seconds % 3600U == 0U) {
        (void)snprintf(destination, capacity, "%luH",
                       (unsigned long)(window_seconds / 3600U));
    } else {
        copy_text(destination, capacity, "window");
    }
}

void sv_token_metric_present_empty(sv_token_metric_presentation_t *presentation)
{
    if(presentation == NULL) return;
    memset(presentation, 0, sizeof(*presentation));
    presentation->provider = SV_HOST_PROVIDER_UNKNOWN;
    presentation->health = SV_APP_TOKEN_HEALTH_UNKNOWN;
    copy_text(presentation->name, sizeof(presentation->name), "Metrics");
    copy_text(presentation->value, sizeof(presentation->value), "--");
}

void sv_token_metric_present(const sv_app_metric_t *metric,
                             sv_token_metric_presentation_t *presentation)
{
    if(presentation == NULL) return;
    if(metric == NULL || !metric->has_metric) {
        sv_token_metric_present_empty(presentation);
        return;
    }
    memset(presentation, 0, sizeof(*presentation));
    presentation->provider = metric->provider;
    presentation->health = metric->health;

    char window[12] = "";
    if(metric->billing_kind == SV_APP_TOKEN_BILLING_API_COST ||
       metric->billing_kind == SV_APP_TOKEN_BILLING_TOKEN_USAGE) {
        copy_text(presentation->name, sizeof(presentation->name), "USAGE");
    } else if(metric->billing_kind == SV_APP_TOKEN_BILLING_SUBSCRIPTION &&
              metric->window_seconds > 0U) {
        format_window(window, sizeof(window), metric->window_seconds);
        copy_text(presentation->name, sizeof(presentation->name), window);
    } else if(metric->label[0] != '\0') {
        copy_text(presentation->name, sizeof(presentation->name), metric->label);
    } else {
        copy_text(presentation->name, sizeof(presentation->name), "USAGE");
    }

    bool has_structured_value =
        metric->billing_kind != SV_APP_TOKEN_BILLING_UNKNOWN;
    if(!has_structured_value && metric->value[0] != '\0') {
        copy_text(presentation->value, sizeof(presentation->value), metric->value);
    } else if(metric->health == SV_APP_TOKEN_HEALTH_ERROR &&
              metric->primary_milli == 0) {
        copy_text(presentation->value, sizeof(presentation->value), "--");
    } else {
        format_metric_value(presentation->value,
                            sizeof(presentation->value),
                            metric,
                            metric->primary_milli);
    }

    if(metric->billing_kind == SV_APP_TOKEN_BILLING_SUBSCRIPTION &&
       metric->window_seconds == 18000U) {
        copy_text(presentation->support_primary,
                  sizeof(presentation->support_primary),
                  "7D");
        format_metric_value(presentation->support_secondary,
                            sizeof(presentation->support_secondary),
                            metric, metric->secondary_milli);
    } else if((metric->flags & TOKEN_METRIC_FLAG_HAS_DAILY_LIMIT) != 0U) {
        char value[17];
        format_metric_value(value, sizeof(value), metric,
                            metric->daily_limit_milli);
        (void)snprintf(presentation->support_primary,
                       sizeof(presentation->support_primary),
                       "DAY LIM %s", value);
    } else if((metric->flags & TOKEN_METRIC_FLAG_HAS_MONTHLY_LIMIT) != 0U) {
        char value[17];
        format_metric_value(value, sizeof(value), metric,
                            metric->monthly_limit_milli);
        (void)snprintf(presentation->support_primary,
                       sizeof(presentation->support_primary),
                       "MONTH %s", value);
    }

}
