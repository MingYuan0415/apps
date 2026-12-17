#ifndef APPS_WEATHER_ALERTS_H
#define APPS_WEATHER_ALERTS_H

#include "weather_service.h"

#include <string.h>
#include <time.h>

typedef struct apps_weather_alert_summary
{
    const char *title;
    unsigned count;
    int64_t next_change;
} apps_weather_alert_summary_t;

/** @brief Summarize active warnings and the next start or expiry in the borrowed dataset. */
static inline apps_weather_alert_summary_t apps_weather_alert_summary(
    const weather_service_alerts_t *alerts, time_t now)
{
    apps_weather_alert_summary_t summary = {0};
    if (alerts == NULL || !alerts->meta.available || alerts->meta.expired ||
            alerts->meta.stale || now <= 0)
    {
        return summary;
    }
    for (size_t index = 0; index < alerts->count; ++index)
    {
        const weather_service_alert_t *alert = &alerts->items[index];
        const int64_t start = alert->starts_at.epoch_seconds > 0 ?
                              alert->starts_at.epoch_seconds : alert->issued_at.epoch_seconds;
        const int64_t end = alert->ends_at.epoch_seconds;
        if (start <= 0 || (end != 0 && end <= now) ||
                strcmp(alert->status, "cancel") == 0 || strcmp(alert->status, "解除") == 0)
        {
            continue;
        }
        const int64_t boundary = start > now ? start : end;
        if (boundary > now && (!summary.next_change || boundary < summary.next_change))
        {
            summary.next_change = boundary;
        }
        if (start <= now)
        {
            if (summary.count == 0U)
            {
                summary.title = alert->title[0] ? alert->title : "气象预警";
            }
            ++summary.count;
        }
    }
    return summary;
}

#endif
