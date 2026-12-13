#define DBG_TAG "home_weather"
#include "mt_log.h"

#include "home_face.h"
#include "app_weather_ui.h"
#include "weather_service.h"

#include "apps_weather_location.h"

#include <stdio.h>
#include <string.h>

static bool _home_format_at(int64_t epoch, int offset, const char *format, char *text, size_t size)
{
    const time_t adjusted = (time_t)(epoch + (int64_t)offset * 60);
    struct tm local;
    return epoch > 0 && gmtime_r(&adjusted, &local) != NULL &&
           strftime(text, size, format, &local) != 0U;
}

static void _home_deadline(time_t *next, int64_t boundary, time_t now)
{
    if (boundary > now && (*next == 0 || boundary < *next))
    {
        *next = (time_t)boundary;
    }
}

static void _home_current(home_face_t *face, const weather_service_snapshot_t *snapshot, bool previous)
{
    const bool present = snapshot != NULL && (snapshot->available_mask & WEATHER_SERVICE_DATA_CURRENT);
    char place[APPS_WEATHER_PLACE_BYTES] = "";
    if (snapshot != NULL && snapshot->location.available)
    {
        apps_weather_location_format(place, sizeof(place), &snapshot->location, previous);
    }
    app_ui_label_set_text_if(face->city, place);
    lv_obj_set_hidden(face->city, !place[0]);
    char value[24] = "";
    char stamp[56] = "";
    const char *condition = "暂无天气";
    if (present)
    {
        const weather_service_current_t *reading = &snapshot->current;
        condition = reading->condition_text[0] ? reading->condition_text : "天气";
        snprintf(value, sizeof(value), reading->temperature_tenths_c % 10 ? "%.1f°" : "%.0f°",
                 reading->temperature_tenths_c / 10.0);
        if (previous || reading->meta.expired || reading->meta.stale)
        {
            const weather_service_time_t *updated = reading->meta.updated_at.epoch_seconds > 0 ?
                                                    &reading->meta.updated_at : &reading->observed_at;
            const char *status = reading->meta.expired ? "已过期" : "缓存";
            char clock[24];
            if (_home_format_at(updated->epoch_seconds, updated->offset_minutes,
                                "%m/%d %H:%M", clock, sizeof(clock)))
            {
                snprintf(stamp, sizeof(stamp), "%s %s", status, clock);
            }
            else
            {
                snprintf(stamp, sizeof(stamp), "%s", status);
            }
        }
        app_weather_ui_set_image(face->image, reading->condition_code, true);
    }
    else
    {
        weather_service_status_snapshot_t status;
        if (snapshot != NULL && (snapshot->available_mask & WEATHER_SERVICE_DATA_HOURLY) &&
                !snapshot->hourly.meta.expired && snapshot->hourly.count > 0U)
        {
            condition = "暂无实况";
        }
        else if (weather_service_get_status(&status) == ESP_OK && !status.configured)
        {
            condition = "天气未配置";
        }
        app_weather_ui_set_image(face->image, UINT16_MAX, true);
    }
    app_ui_label_set_text_if(face->temperature, value);
    app_ui_label_set_text_if(face->condition, condition);
    app_ui_label_set_text_if(face->stamp, stamp);
    lv_obj_set_hidden(face->temperature, !present);
    lv_obj_set_hidden(face->stamp, !stamp[0]);
}

static void _home_hours(home_face_t *face, const weather_service_snapshot_t *snapshot,
                        time_t now, time_t *next)
{
    int64_t last = 0;
    if (snapshot != NULL && (snapshot->available_mask & WEATHER_SERVICE_DATA_HOURLY) &&
            !snapshot->hourly.meta.expired)
    {
        for (size_t index = 0; index < snapshot->hourly.count; ++index)
        {
            const int64_t at = snapshot->hourly.items[index].forecast_at.epoch_seconds;
            if (at > last)
            {
                last = at;
            }
        }
        if (now > 0)
        {
            _home_deadline(next, last, now);
        }
    }
    const bool available = last > 0 && (now <= 0 || last > now);
    lv_obj_set_hidden(face->forecast, !available);
    lv_obj_set_hidden(face->weather_arrow, available);
}

static void _home_alert(home_face_t *face, const weather_service_snapshot_t *snapshot,
                        time_t now, time_t *next)
{
    const char *title = NULL;
    if (snapshot != NULL && (snapshot->available_mask & WEATHER_SERVICE_DATA_ALERTS) &&
            !snapshot->alerts.meta.expired && !snapshot->alerts.meta.stale && now > 0)
    {
        for (size_t index = 0; index < snapshot->alerts.count; ++index)
        {
            const weather_service_alert_t *alert = &snapshot->alerts.items[index];
            const int64_t start = alert->starts_at.epoch_seconds > 0 ?
                                  alert->starts_at.epoch_seconds : alert->issued_at.epoch_seconds;
            const int64_t end = alert->ends_at.epoch_seconds;
            _home_deadline(next, start, now);
            _home_deadline(next, end, now);
            if (title == NULL && start > 0 && start <= now &&
                    (end == 0 || now < end) &&
                    strcmp(alert->status, "cancel") != 0 && strcmp(alert->status, "解除") != 0)
            {
                title = alert->title[0] ? alert->title : "气象预警";
            }
        }
    }
    lv_obj_set_hidden(face->alert, title == NULL);
    if (title != NULL)
    {
        app_ui_label_set_text_if(face->alert_title, title);
    }
}

time_t home_weather_refresh(home_face_t *face, time_t now)
{
    const weather_service_snapshot_t *snapshot = NULL;
    bool previous = false;
    const bool acquired = weather_service_display_acquire(&snapshot, &previous) == ESP_OK && snapshot != NULL;
    if (!acquired)
    {
        snapshot = NULL;
    }
    time_t next = 0;
    _home_current(face, snapshot, previous);
    _home_hours(face, previous ? NULL : snapshot, now, &next);
    _home_alert(face, previous ? NULL : snapshot, now, &next);
    if (acquired)
    {
        weather_service_snapshot_release(snapshot);
    }
    return next;
}
