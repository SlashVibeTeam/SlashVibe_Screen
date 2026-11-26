#include "slashvibe_metric_format.h"

#include <stdbool.h>
#include <stdio.h>

typedef struct {
    uint64_t scale;
    const char *suffix;
} sv_ui_metric_unit_t;

static const sv_ui_metric_unit_t s_metric_units[] = {
    {UINT64_C(1), ""},
    {UINT64_C(1000), "K"},
    {UINT64_C(1000000), "M"},
    {UINT64_C(1000000000), "B"},
    {UINT64_C(1000000000000), "T"},
    {UINT64_C(1000000000000000), "Q"},
};

static const char *provider_short_name(sv_host_provider_t provider)
{
    switch(provider) {
    case SV_HOST_PROVIDER_CLAUDE: return "Claude";
    case SV_HOST_PROVIDER_CODEX:
    case SV_HOST_PROVIDER_CODEX_APP: return "Codex";
    case SV_HOST_PROVIDER_GEMINI: return "Gemini";
    case SV_HOST_PROVIDER_CURSOR: return "Cursor";
    case SV_HOST_PROVIDER_UNKNOWN:
    default: return "Provider";
    }
}

static bool is_token_total(const sv_app_metric_t *metric)
{
    return metric->billing_kind == SV_APP_TOKEN_BILLING_TOKEN_USAGE ||
           (metric->unit[0] == 'T' && metric->unit[1] == 'O' &&
            metric->unit[2] == 'K' && metric->unit[3] == '\0');
}

static uint8_t decimal_places(uint64_t whole)
{
    if(whole < 10U) return 2U;
    if(whole < 100U) return 1U;
    return 0U;
}

static uint64_t rounded_at_scale(uint64_t value, uint64_t scale, uint8_t decimals)
{
    uint64_t divisor = decimals == 2U ? 100U : decimals == 1U ? 10U : 1U;
    uint64_t step = scale / divisor;
    if(step <= 1U) return value;
    return ((value + step / 2U) / step) * step;
}

void sv_ui_metric_format_compact_count(char *buf, size_t size, int64_t milli)
{
    if(buf == NULL || size == 0U) return;

    uint64_t value = milli > 0 ? (uint64_t)milli / 1000U : 0U;
    size_t unit_index = 0U;
    const size_t unit_count = sizeof(s_metric_units) / sizeof(s_metric_units[0]);
    while(unit_index + 1U < unit_count &&
          value >= s_metric_units[unit_index + 1U].scale) {
        unit_index++;
    }

    uint64_t rounded = value;
    while(unit_index > 0U) {
        const uint64_t scale = s_metric_units[unit_index].scale;
        const uint8_t decimals = decimal_places(value / scale);
        rounded = rounded_at_scale(value, scale, decimals);
        if(unit_index + 1U >= unit_count ||
           rounded < s_metric_units[unit_index + 1U].scale) {
            break;
        }
        unit_index++;
    }

    const uint64_t scale = s_metric_units[unit_index].scale;
    const uint64_t whole = rounded / scale;
    uint8_t decimals = unit_index == 0U ? 0U : decimal_places(whole);
    uint64_t fraction = 0U;
    if(decimals == 2U) {
        fraction = ((rounded % scale) * 100U) / scale;
        if(fraction % 10U == 0U) {
            fraction /= 10U;
            decimals = fraction == 0U ? 0U : 1U;
        }
    } else if(decimals == 1U) {
        fraction = ((rounded % scale) * 10U) / scale;
        if(fraction == 0U) decimals = 0U;
    }

    if(decimals == 2U) {
        snprintf(buf, size, "%llu.%02llu%s",
                 (unsigned long long)whole,
                 (unsigned long long)fraction,
                 s_metric_units[unit_index].suffix);
    } else if(decimals == 1U) {
        snprintf(buf, size, "%llu.%llu%s",
                 (unsigned long long)whole,
                 (unsigned long long)fraction,
                 s_metric_units[unit_index].suffix);
    } else {
        snprintf(buf, size, "%llu%s",
                 (unsigned long long)whole,
                 s_metric_units[unit_index].suffix);
    }
}

void sv_ui_metric_format_provider_label(char *buf,
                                        size_t size,
                                        const sv_app_metric_t *metric)
{
    if(buf == NULL || size == 0U || metric == NULL) return;

    if(metric->billing_kind == SV_APP_TOKEN_BILLING_API_COST || is_token_total(metric)) {
        snprintf(buf, size, "%s USAGE", provider_short_name(metric->provider));
        return;
    }
    if(metric->label[0] != '\0') {
        snprintf(buf, size, "%s", metric->label);
        return;
    }

    char billing[16];
    if(metric->billing_kind == SV_APP_TOKEN_BILLING_SUBSCRIPTION &&
       metric->window_seconds >= 3600U && metric->window_seconds < 86400U) {
        snprintf(billing, sizeof(billing), "%luH",
                 (unsigned long)(metric->window_seconds / 3600U));
    } else {
        const char *label = metric->billing_kind == SV_APP_TOKEN_BILLING_SUBSCRIPTION ? "PLAN" :
                            "USAGE";
        snprintf(billing, sizeof(billing), "%s", label);
    }
    snprintf(buf, size, "%s %s", provider_short_name(metric->provider), billing);
}
