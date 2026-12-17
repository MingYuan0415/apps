#include "apps_weather_alerts.h"

#include <assert.h>

int main(void)
{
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
