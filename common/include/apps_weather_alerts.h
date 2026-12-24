#ifndef __APPS_WEATHER_ALERTS_H__
#define __APPS_WEATHER_ALERTS_H__

#include "weather_service.h"

#include <string.h>
#include <strings.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum apps_weather_alert_phase
{
    APPS_WEATHER_ALERT_UNKNOWN,
    APPS_WEATHER_ALERT_UPCOMING,
    APPS_WEATHER_ALERT_ACTIVE,
    APPS_WEATHER_ALERT_ENDED,
    APPS_WEATHER_ALERT_CANCELLED,
} apps_weather_alert_phase_t;

typedef struct apps_weather_alert_window
{
    apps_weather_alert_phase_t phase;
    int64_t next_change;
} apps_weather_alert_window_t;

typedef struct apps_weather_alert_summary
{
    const char *title;
    unsigned count;
    int64_t next_change;
} apps_weather_alert_summary_t;

/** @brief Recognize terminal provider statuses even when a future end time is still present. */
static inline apps_weather_alert_phase_t _apps_weather_alert_terminal(const char *status)
{
    static const struct
    {
        const char *status;
        apps_weather_alert_phase_t phase;
    } terminal[] =
    {
        {"cancel", APPS_WEATHER_ALERT_CANCELLED},
        {"canceled", APPS_WEATHER_ALERT_CANCELLED},
        {"cancelled", APPS_WEATHER_ALERT_CANCELLED},
        {"解除", APPS_WEATHER_ALERT_CANCELLED},
        {"已解除", APPS_WEATHER_ALERT_CANCELLED},
        {"取消", APPS_WEATHER_ALERT_CANCELLED},
        {"已取消", APPS_WEATHER_ALERT_CANCELLED},
        {"expire", APPS_WEATHER_ALERT_ENDED},
        {"expired", APPS_WEATHER_ALERT_ENDED},
        {"过期", APPS_WEATHER_ALERT_ENDED},
        {"已过期", APPS_WEATHER_ALERT_ENDED},
        {"已结束", APPS_WEATHER_ALERT_ENDED},
    };
    status += strspn(status, " \t\r\n");
    size_t length = strlen(status);
    while (length > 0U && strchr(" \t\r\n", status[length - 1U]) != NULL)
    {
        --length;
    }
    for (size_t i = 0; i < sizeof(terminal) / sizeof(terminal[0]); ++i)
    {
        if (strlen(terminal[i].status) == length && strncasecmp(status, terminal[i].status, length) == 0)
        {
            return terminal[i].phase;
        }
    }
    return APPS_WEATHER_ALERT_UNKNOWN;
}

/** @brief Resolve one warning on the half-open interval from start (or issue) to expiry. */
static inline apps_weather_alert_window_t apps_weather_alert_window(
    const weather_service_alert_t *alert, const weather_service_dataset_meta_t *meta, time_t now)
{
    apps_weather_alert_window_t window = {_apps_weather_alert_terminal(alert->status), 0};
    if (window.phase != APPS_WEATHER_ALERT_UNKNOWN || !meta->available ||
            meta->expired || meta->stale || now <= 0)
    {
        return window;
    }
    const int64_t start = alert->starts_at.epoch_seconds > 0 ?
                          alert->starts_at.epoch_seconds : alert->issued_at.epoch_seconds;
    const int64_t end = alert->ends_at.epoch_seconds;
    if (end > 0 && end <= now)
    {
        window.phase = APPS_WEATHER_ALERT_ENDED;
    }
    else if (start > 0 && (end == 0 || end > start))
    {
        window.phase = start > now ? APPS_WEATHER_ALERT_UPCOMING : APPS_WEATHER_ALERT_ACTIVE;
        window.next_change = start > now ? start : end;
    }
    return window;
}

/** @brief Summarize active warnings and the next start or expiry in the borrowed dataset. */
static inline apps_weather_alert_summary_t apps_weather_alert_summary(
    const weather_service_alerts_t *alerts, time_t now)
{
    apps_weather_alert_summary_t summary = {NULL, 0U, 0};
    if (alerts == NULL || !alerts->meta.available || alerts->meta.expired ||
            alerts->meta.stale || now <= 0)
    {
        return summary;
    }
    for (size_t index = 0; index < alerts->count; ++index)
    {
        const weather_service_alert_t *alert = &alerts->items[index];
        const apps_weather_alert_window_t window = apps_weather_alert_window(alert, &alerts->meta, now);
        const int64_t boundary = window.next_change;
        if (boundary > now && (!summary.next_change || boundary < summary.next_change))
        {
            summary.next_change = boundary;
        }
        if (window.phase == APPS_WEATHER_ALERT_ACTIVE)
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

#ifdef __cplusplus
}
#endif

#endif /* __APPS_WEATHER_ALERTS_H__ */
