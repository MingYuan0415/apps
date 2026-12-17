#include "weather_alert_text.h"

#include <assert.h>
#include <string.h>

static void _test_severity(void)
{
    assert(strcmp(weather_alert_severity_text(NULL), "级别未知") == 0);
    assert(strcmp(weather_alert_severity_text(""), "级别未知") == 0);
    assert(strcmp(weather_alert_severity_text(" \t"), "级别未知") == 0);
    assert(strcmp(weather_alert_severity_text("unknown"), "级别未知") == 0);
    assert(strcmp(weather_alert_severity_text("Unknown"), "级别未知") == 0);
    assert(strcmp(weather_alert_severity_text(" unknown "), "级别未知") == 0);
    assert(strcmp(weather_alert_severity_text("minor"), "较弱") == 0);
    assert(strcmp(weather_alert_severity_text("Minor"), "较弱") == 0);
    assert(strcmp(weather_alert_severity_text("moderate"), "中等") == 0);
    assert(strcmp(weather_alert_severity_text("MODERATE"), "中等") == 0);
    assert(strcmp(weather_alert_severity_text("severe"), "严重") == 0);
    assert(strcmp(weather_alert_severity_text(" Severe "), "严重") == 0);
    assert(strcmp(weather_alert_severity_text("extreme"), "特别严重") == 0);
    assert(strcmp(weather_alert_severity_text("critical"), "级别未知") == 0);

    /* Chinese data passes through without remapping. */
    static const char *const chinese[] = { "中等", "较弱", "严重", "未知" };
    for (size_t index = 0U; index < sizeof(chinese) / sizeof(chinese[0]);
            ++index)
    {
        const char *result = weather_alert_severity_text(chinese[index]);
        assert(result == chinese[index]);
        assert(strcmp(result, chinese[index]) == 0);
    }
    const char *mixed = "中等 (moderate)";
    assert(weather_alert_severity_text(mixed) == mixed);
}

static void _test_status(void)
{
    assert(strcmp(weather_alert_status_text(NULL), "状态未知") == 0);
    assert(strcmp(weather_alert_status_text(""), "状态未知") == 0);
    assert(strcmp(weather_alert_status_text(" \r\n"), "状态未知") == 0);
    assert(strcmp(weather_alert_status_text("unknown"), "状态未知") == 0);
    assert(strcmp(weather_alert_status_text("active"), "预警中") == 0);
    assert(strcmp(weather_alert_status_text("Active"), "预警中") == 0);
    assert(strcmp(weather_alert_status_text(" ACTIVE "), "预警中") == 0);
    assert(strcmp(weather_alert_status_text("update"), "已更新") == 0);
    assert(strcmp(weather_alert_status_text("updated"), "已更新") == 0);
    assert(strcmp(weather_alert_status_text("cancel"), "已解除") == 0);
    assert(strcmp(weather_alert_status_text("canceled"), "已解除") == 0);
    assert(strcmp(weather_alert_status_text("cancelled"), "已解除") == 0);
    assert(strcmp(weather_alert_status_text("expired"), "已过期") == 0);
    assert(strcmp(weather_alert_status_text("pending"), "状态未知") == 0);

    /* Chinese statuses, including values used by the localized API, pass
     * through unchanged rather than being treated as unknown English. */
    static const char *const chinese[] =
    {
        "预警中", "生效中", "解除", "已解除", "取消", "未知",
    };
    for (size_t index = 0U; index < sizeof(chinese) / sizeof(chinese[0]);
            ++index)
    {
        const char *result = weather_alert_status_text(chinese[index]);
        assert(result == chinese[index]);
        assert(strcmp(result, chinese[index]) == 0);
    }
    const char *mixed = "预警中(active)";
    assert(weather_alert_status_text(mixed) == mixed);
}

static void _test_type(void)
{
    assert(strcmp(weather_alert_type_text(NULL), "--") == 0);
    assert(strcmp(weather_alert_type_text(""), "--") == 0);
    assert(strcmp(weather_alert_type_text(" "), "--") == 0);
    assert(strcmp(weather_alert_type_text("Weather"), "天气") == 0);
    assert(strcmp(weather_alert_type_text("typhoon"), "台风") == 0);
    assert(strcmp(weather_alert_type_text("Rainstorm"), "暴雨") == 0);
    assert(strcmp(weather_alert_type_text("High temperature"), "高温") == 0);
    assert(strcmp(weather_alert_type_text("HIGH TEMPERATURE"), "高温") == 0);
    assert(strcmp(weather_alert_type_text("road icing"), "道路结冰") == 0);
    assert(strcmp(weather_alert_type_text("Unknown"), "未知") == 0);

    /* Chinese type names and custom non-ASCII values remain untouched. */
    static const char *const chinese[] = { "暴雨", "台风", "高温", "未知" };
    for (size_t index = 0U; index < sizeof(chinese) / sizeof(chinese[0]);
            ++index)
    {
        assert(weather_alert_type_text(chinese[index]) == chinese[index]);
    }
    const char *custom = "Volcanic ash";
    assert(weather_alert_type_text(custom) == custom);
}

int main(void)
{
    _test_severity();
    _test_status();
    _test_type();
    return 0;
}
