#include "apps_weather_alerts.h"

#include <assert.h>
#include <string.h>

static void test_alert_phases(void)
{
    weather_service_alerts_t alerts =
    {
        .meta.available = true,
        .count = 1U,
        .items =
        {
            {
                .issued_at.epoch_seconds = 10, .starts_at.epoch_seconds = 20, .ends_at.epoch_seconds = 30,
                .status = "active"
            },
        },
    };
    weather_service_alert_t *item = &alerts.items[0];
    assert(apps_weather_alert_window(item, &alerts.meta, 0).phase == APPS_WEATHER_ALERT_UNKNOWN);
    assert(apps_weather_alert_window(item, &alerts.meta, 19).phase == APPS_WEATHER_ALERT_UPCOMING);
    assert(apps_weather_alert_window(item, &alerts.meta, 20).phase == APPS_WEATHER_ALERT_ACTIVE);
    assert(apps_weather_alert_window(item, &alerts.meta, 30).phase == APPS_WEATHER_ALERT_ENDED);
    alerts.meta.stale = true;
    assert(apps_weather_alert_window(item, &alerts.meta, 21).phase == APPS_WEATHER_ALERT_UNKNOWN);
    alerts.meta.stale = false;
    alerts.meta.expired = true;
    assert(apps_weather_alert_window(item, &alerts.meta, 21).phase == APPS_WEATHER_ALERT_UNKNOWN);
    alerts.meta.expired = false;
    static const char *const cancelled[] = {"  CANCELED ", "cancelled", "已解除", "取消"};
    for (size_t i = 0; i < sizeof(cancelled) / sizeof(cancelled[0]); ++i)
    {
        strcpy(item->status, cancelled[i]);
        assert(apps_weather_alert_window(item, &alerts.meta, 19).phase == APPS_WEATHER_ALERT_CANCELLED);
        assert(apps_weather_alert_summary(&alerts, 19).next_change == 0);
        assert(apps_weather_alert_summary(&alerts, 20).count == 0U);
    }
    static const char *const ended[] = {"Expired", "expire", "已过期", "已结束"};
    for (size_t i = 0; i < sizeof(ended) / sizeof(ended[0]); ++i)
    {
        strcpy(item->status, ended[i]);
        assert(apps_weather_alert_window(item, &alerts.meta, 20).phase == APPS_WEATHER_ALERT_ENDED);
        assert(apps_weather_alert_summary(&alerts, 20).count == 0U);
    }
    strcpy(item->status, "updated");
    item->starts_at.epoch_seconds = 0;
    assert(apps_weather_alert_window(item, &alerts.meta, 10).phase == APPS_WEATHER_ALERT_ACTIVE);
    item->issued_at.epoch_seconds = 0;
    assert(apps_weather_alert_window(item, &alerts.meta, 10).phase == APPS_WEATHER_ALERT_UNKNOWN);
    item->starts_at.epoch_seconds = 31;
    assert(apps_weather_alert_summary(&alerts, 10).next_change == 0);
}

int main(void)
{
    test_alert_phases();
    weather_service_alerts_t alerts =
    {
        .meta.available = true,
        .count = 4U,
        .items =
        {
            {.starts_at.epoch_seconds = 10, .status = "解除"},
            {.starts_at.epoch_seconds = 10, .status = "cancel"},
            {.issued_at.epoch_seconds = 20, .ends_at.epoch_seconds = 40, .title = "Rain"},
            {.issued_at.epoch_seconds = 10, .starts_at.epoch_seconds = 30, .title = "Wind"},
        },
    };
    apps_weather_alert_summary_t summary = apps_weather_alert_summary(&alerts, 15);
    assert(summary.title == NULL && summary.count == 0U && summary.next_change == 20);
    summary = apps_weather_alert_summary(&alerts, 20);
    assert(summary.title == alerts.items[2].title && summary.count == 1U && summary.next_change == 30);
    summary = apps_weather_alert_summary(&alerts, 30);
    assert(summary.title == alerts.items[2].title && summary.count == 2U && summary.next_change == 40);
    summary = apps_weather_alert_summary(&alerts, 40);
    assert(summary.title == alerts.items[3].title && summary.count == 1U && summary.next_change == 0);
    alerts.meta.stale = true;
    assert(apps_weather_alert_summary(&alerts, 30).count == 0U);
    alerts.meta.stale = false;
    alerts.meta.expired = true;
    assert(apps_weather_alert_summary(&alerts, 30).count == 0U);
    alerts.meta.expired = false;
    alerts.meta.available = false;
    assert(apps_weather_alert_summary(&alerts, 30).count == 0U);
    return 0;
}
