#include "weather_alert_text.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct weather_alert_text_mapping
{
    const char *api_text;
    const char *zh_text;
} weather_alert_text_mapping_t;

static const weather_alert_text_mapping_t s_severity_map[] =
{
    { "unknown", "级别未知" },
    { "minor", "较弱" },
    { "weak", "较弱" },
    { "moderate", "中等" },
    { "medium", "中等" },
    { "severe", "严重" },
    { "extreme", "特别严重" },
};

static const weather_alert_text_mapping_t s_status_map[] =
{
    { "unknown", "状态未知" },
    { "active", "预警中" },
    { "update", "已更新" },
    { "updated", "已更新" },
    { "cancel", "已解除" },
    { "canceled", "已解除" },
    { "cancelled", "已解除" },
    { "expire", "已过期" },
    { "expired", "已过期" },
};

static const weather_alert_text_mapping_t s_type_map[] =
{
    { "unknown", "未知" },
    { "weather", "天气" },
    { "typhoon", "台风" },
    { "rainstorm", "暴雨" },
    { "snowstorm", "暴雪" },
    { "cold wave", "寒潮" },
    { "coldwave", "寒潮" },
    { "gale", "大风" },
    { "strong wind", "大风" },
    { "sandstorm", "沙尘暴" },
    { "sand storm", "沙尘暴" },
    { "high temperature", "高温" },
    { "heatwave", "高温" },
    { "drought", "干旱" },
    { "thunderstorm", "雷电" },
    { "lightning", "雷电" },
    { "hail", "冰雹" },
    { "frost", "霜冻" },
    { "heavy fog", "大雾" },
    { "fog", "大雾" },
    { "haze", "霾" },
    { "road icing", "道路结冰" },
};

static bool _weather_alert_text_has_non_ascii(const char *text)
{
    for (const unsigned char *cursor = (const unsigned char *)text;
            *cursor != 0U; ++cursor)
    {
        if (*cursor >= 0x80U)
        {
            return true;
        }
    }
    return false;
}

static bool _weather_alert_text_is_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

static bool _weather_alert_text_trim(const char *text, size_t *start,
                                     size_t *end)
{
    size_t first = 0U;
    size_t last = strlen(text);
    while (first < last && _weather_alert_text_is_space(text[first]))
    {
        ++first;
    }
    while (last > first && _weather_alert_text_is_space(text[last - 1U]))
    {
        --last;
    }
    *start = first;
    *end = last;
    return first < last;
}

static bool _weather_alert_text_matches(const char *text, size_t start,
                                        size_t end, const char *literal)
{
    const size_t length = end - start;
    if (length != strlen(literal))
    {
        return false;
    }
    for (size_t index = 0U; index < length; ++index)
    {
        char value = text[start + index];
        if (value >= 'A' && value <= 'Z')
        {
            value = (char)(value + ('a' - 'A'));
        }
        if (value != literal[index])
        {
            return false;
        }
    }
    return true;
}

static const char *_weather_alert_text_lookup(const char *text, size_t start,
        size_t end, const weather_alert_text_mapping_t *mapping,
        size_t count)
{
    for (size_t index = 0U; index < count; ++index)
    {
        if (_weather_alert_text_matches(text, start, end,
                                        mapping[index].api_text))
        {
            return mapping[index].zh_text;
        }
    }
    return NULL;
}

const char *weather_alert_severity_text(const char *severity)
{
    if (severity == NULL)
    {
        return "级别未知";
    }
    if (_weather_alert_text_has_non_ascii(severity))
    {
        return severity;
    }
    size_t start = 0U;
    size_t end = 0U;
    if (!_weather_alert_text_trim(severity, &start, &end))
    {
        return "级别未知";
    }
    const char *text = _weather_alert_text_lookup(severity, start, end,
        s_severity_map,
        sizeof(s_severity_map) /
        sizeof(s_severity_map[0]));
    return text != NULL ? text : "级别未知";
}

const char *weather_alert_status_text(const char *status)
{
    if (status == NULL)
    {
        return "状态未知";
    }
    if (_weather_alert_text_has_non_ascii(status))
    {
        return status;
    }
    size_t start = 0U;
    size_t end = 0U;
    if (!_weather_alert_text_trim(status, &start, &end))
    {
        return "状态未知";
    }
    const char *text = _weather_alert_text_lookup(status, start, end,
        s_status_map,
        sizeof(s_status_map) /
        sizeof(s_status_map[0]));
    return text != NULL ? text : "状态未知";
}

const char *weather_alert_type_text(const char *type_name)
{
    if (type_name == NULL)
    {
        return "--";
    }
    if (_weather_alert_text_has_non_ascii(type_name))
    {
        return type_name;
    }
    size_t start = 0U;
    size_t end = 0U;
    if (!_weather_alert_text_trim(type_name, &start, &end))
    {
        return "--";
    }
    const char *text = _weather_alert_text_lookup(type_name, start, end,
        s_type_map,
        sizeof(s_type_map) /
        sizeof(s_type_map[0]));
    return text != NULL ? text : type_name;
}
