#define DBG_TAG "weather_forecast"
#include "mt_log.h"

#include "weather_app_internal.h"

#include <stdio.h>
#include <string.h>

#define WEATHER_HOURLY_INITIAL_ROWS 4U
#define WEATHER_HOURLY_BATCH_ROWS   2U
#define WEATHER_HOURLY_BATCH_MS     16U

typedef enum weather_forecast_segment
{
    WEATHER_FORECAST_CURRENT = 0,
    WEATHER_FORECAST_HOURLY,
    WEATHER_FORECAST_DAILY,
    WEATHER_FORECAST_COUNT,
} weather_forecast_segment_t;

typedef struct weather_hour_row
{
    lv_obj_t *date;
    lv_obj_t *time;
    lv_obj_t *icon;
    lv_obj_t *temperature;
    lv_obj_t *chance;
    lv_obj_t *condition;
    lv_obj_t *rain;
    lv_obj_t *detail;
    uint32_t image_id;
} weather_hour_row_t;

typedef struct weather_forecast_state
{
    app_ui_page_t page;
    weather_sky_t sky;
    lv_obj_t *buttons[WEATHER_FORECAST_COUNT];
    lv_obj_t *tiles[WEATHER_FORECAST_COUNT];
    lv_obj_t *tileview;
    lv_obj_t *source[WEATHER_FORECAST_COUNT];
    lv_obj_t *status[WEATHER_FORECAST_COUNT];
    lv_obj_t *rows[WEATHER_FORECAST_COUNT];
    const weather_service_snapshot_t *snapshot;
    event_bus_sub_handle_t subscription;
    weather_forecast_segment_t segment;
    bool dirty[WEATHER_FORECAST_COUNT];
    weather_hour_row_t hours[WEATHER_SERVICE_MAX_HOURS];
    uint8_t hour_count;
    uint8_t rendered_hours;
    lv_timer_t *hour_timer;
    lv_obj_t *more_hours;
    lv_obj_t *interval;
    lv_obj_t *scale;
    lv_obj_t *chart;
    lv_chart_series_t *series;
} weather_forecast_state_t;

_Static_assert(sizeof(weather_forecast_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Weather forecast state exceeds the lifecycle arena slot");

static void _weather_forecast_status(weather_forecast_state_t *state)
{
    const weather_service_snapshot_t *snapshot = state->snapshot;
    const weather_service_dataset_meta_t *meta = NULL;
    if (snapshot != NULL)
    {
        meta = state->segment == WEATHER_FORECAST_CURRENT ? &snapshot->current.meta :
               state->segment == WEATHER_FORECAST_HOURLY ? &snapshot->hourly.meta : &snapshot->daily.meta;
    }
    const bool available = meta != NULL && meta->available;
    char text[96];
    weather_ui_format_source(meta, text, sizeof(text));
    app_ui_label_set_text_if(state->source[state->segment], text);

    weather_service_status_snapshot_t status = {0};
    const bool known = weather_service_get_status(&status) == ESP_OK;
    const char *message = known ? weather_ui_state_short_text(status.state) : "天气服务不可用";
    const char *subject = state->segment == WEATHER_FORECAST_CURRENT ? "实况" : "预报";
    app_ui_status_t color = known ? weather_ui_state_color(status.state) : APP_UI_STATUS_ERROR;
    if (available && (meta->expired || meta->stale))
    {
        snprintf(text, sizeof(text), "%s%s%s数据%s", message, message[0] ? " · " : "",
                 subject, meta->expired ? "已过期" : "来自缓存");
        color = APP_UI_STATUS_WARNING;
    }
    else if (known && snapshot != NULL && (snapshot->available_mask &
                                           (WEATHER_SERVICE_DATA_CURRENT | WEATHER_SERVICE_DATA_HOURLY | WEATHER_SERVICE_DATA_DAILY)) &&
             (status.state == WEATHER_SERVICE_STATE_DEGRADED ||
              status.state == WEATHER_SERVICE_STATE_AUTH_ERROR ||
              status.state == WEATHER_SERVICE_STATE_RATE_LIMITED))
    {
        snprintf(text, sizeof(text), "%s，显示已有数据", message);
    }
    else
    {
        snprintf(text, sizeof(text), "%s", message);
    }
    lv_obj_t *notice = state->status[state->segment];
    lv_obj_set_hidden(notice, !text[0]);
    weather_ui_status(notice, text, color);
}

static lv_obj_t *_weather_forecast_row(lv_obj_t *parent, bool divider)
{
    lv_obj_t *row = weather_ui_container(parent, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    if (divider)
    {
        lv_obj_set_style_pad_top(row, APP_UI_GAP_TIGHT, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(WEATHER_COLOR_DIVIDER), 0);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(row, 1, 0);
    }
    return row;
}

static lv_obj_t *_weather_forecast_column(lv_obj_t *parent)
{
    lv_obj_t *column = weather_ui_container(parent, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(column, 0);
    lv_obj_set_flex_grow(column, 1);
    lv_obj_set_style_pad_row(column, 4, 0);
    return column;
}

static lv_obj_t *_weather_forecast_wrap(lv_obj_t *parent, const char *text, uint32_t color)
{
    lv_obj_t *label = weather_ui_caption(parent, text, color);
    lv_obj_set_width(label, LV_PCT(100));
    return label;
}

static void _weather_forecast_metric(lv_obj_t *row, const char *name, const char *value)
{
    lv_obj_set_style_pad_top(row, 4, 0);
    lv_obj_t *column = _weather_forecast_column(row);
    lv_obj_set_style_pad_row(column, 0, 0);
    weather_ui_caption(column, name, WEATHER_COLOR_MUTED);
    _weather_forecast_wrap(column, value, WEATHER_COLOR_TEXT);
}

static void _weather_forecast_now(lv_obj_t *tile, const weather_service_snapshot_t *snapshot)
{
    if (snapshot == NULL || !snapshot->current.meta.available)
    {
        _weather_forecast_wrap(tile, "暂无实况数据", WEATHER_COLOR_MUTED);
        return;
    }
    const weather_service_current_t *current = &snapshot->current;
    lv_obj_t *row = _weather_forecast_row(tile, false);
    weather_ui_small_icon(row, current->condition_code);
    lv_obj_t *condition = weather_ui_text_label(row, APP_THEME_FONT_BODY);
    lv_obj_set_width(condition, 0);
    lv_obj_set_flex_grow(condition, 1);
    lv_label_set_text(condition, current->condition_text[0] ? current->condition_text : "天气未知");
    char value[64];
    snprintf(value, sizeof(value), "%.1f°", current->temperature_tenths_c / 10.0);
    lv_obj_t *temperature = weather_ui_text_label(row, APP_THEME_FONT_BIGL);
    lv_label_set_text(temperature, value);

    row = _weather_forecast_row(tile, true);
    snprintf(value, sizeof(value), "%.1f°C", current->feels_like_tenths_c / 10.0);
    _weather_forecast_metric(row, "体感", value);
    snprintf(value, sizeof(value), "%u%%", (unsigned)current->humidity_percent);
    _weather_forecast_metric(row, "湿度", value);
    row = _weather_forecast_row(tile, true);
    snprintf(value, sizeof(value), "%.1f mm", current->precipitation_tenths_mm / 10.0);
    _weather_forecast_metric(row, "降水量", value);
    snprintf(value, sizeof(value), "%.1f km", current->visibility_tenths_km / 10.0);
    _weather_forecast_metric(row, "能见度", value);
    row = _weather_forecast_row(tile, true);
    snprintf(value, sizeof(value), "%.0f km/h", current->wind_speed_tenths_kmh / 10.0);
    _weather_forecast_metric(row, "风速", value);
    snprintf(value, sizeof(value), "%u hPa", (unsigned)current->pressure_hpa);
    _weather_forecast_metric(row, "气压", value);
    row = _weather_forecast_row(tile, true);
    _weather_forecast_metric(row, "风向", current->wind_direction[0] ? current->wind_direction : "--");
    const char *scale = current->wind_scale;
    snprintf(value, sizeof(value), "%s%s", scale[0] ? scale : "--",
             scale[0] && !strstr(scale, "级") ? " 级" : "");
    _weather_forecast_metric(row, "风力", value);
}

static void _weather_forecast_chart(weather_forecast_state_t *state,
                                    const weather_service_hourly_t *hourly)
{
    int32_t low = hourly->items[0].temperature_tenths_c;
    int32_t high = low;
    for (uint8_t index = 1; index < hourly->count; ++index)
    {
        int32_t value = hourly->items[index].temperature_tenths_c;
        if (value < low)
        {
            low = value;
        }
        if (value > high)
        {
            high = value;
        }
    }
    if (state->chart == NULL)
    {
        lv_obj_t *tile = state->rows[WEATHER_FORECAST_HOURLY];
        lv_obj_t *row = _weather_forecast_row(tile, false);
        state->interval = weather_ui_caption(row, "", WEATHER_COLOR_MUTED);
        state->scale = weather_ui_caption(row, "", WEATHER_COLOR_SUN);
        lv_obj_t *chart = lv_chart_create(tile);
        state->chart = chart;
        lv_obj_set_size(chart, LV_PCT(100), 72);
        app_ui_make_passive(chart, false);
        lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
        lv_chart_set_point_count(chart, hourly->count);
        lv_chart_set_div_line_count(chart, 3, 0);
        lv_obj_set_style_bg_opa(chart, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(chart, 0, 0);
        lv_obj_set_style_pad_all(chart, 4, 0);
        lv_obj_set_style_line_color(chart, lv_color_hex(WEATHER_COLOR_DIVIDER), LV_PART_MAIN);
        state->series = lv_chart_add_series(chart, lv_color_hex(WEATHER_COLOR_SUN),
                                            LV_CHART_AXIS_PRIMARY_Y);
    }
    else if (state->hour_count != hourly->count)
    {
        lv_chart_set_point_count(state->chart, hourly->count);
    }
    char start[20], end[20], text[64];
    weather_ui_format_time(&hourly->items[0].forecast_at, "%H:%M", start, sizeof(start));
    weather_ui_format_time(&hourly->items[hourly->count - 1U].forecast_at, "%H:%M", end, sizeof(end));
    snprintf(text, sizeof(text), "%s - %s", start, end);
    app_ui_label_set_text_if(state->interval, text);
    snprintf(text, sizeof(text), "%.0f° ~ %.0f°", low / 10.0, high / 10.0);
    app_ui_label_set_text_if(state->scale, text);
    lv_chart_set_axis_range(state->chart, LV_CHART_AXIS_PRIMARY_Y, low - 10, high + 10);
    if (state->series != NULL)
    {
        for (uint8_t index = 0; index < hourly->count; ++index)
        {
            lv_chart_set_next_value(state->chart, state->series, hourly->items[index].temperature_tenths_c);
        }
    }
}

static void _weather_forecast_create_hour(weather_forecast_state_t *state, uint8_t index, uint16_t code)
{
    lv_obj_t *tile = state->rows[WEATHER_FORECAST_HOURLY];
    if (index >= WEATHER_HOURLY_INITIAL_ROWS)
    {
        /* Start appended rows below the first screen so flex layout
         * doesn't invalidate the visible chart on every batch. */
        if (state->more_hours == NULL)
        {
            state->more_hours = weather_ui_container(tile, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_row(state->more_hours, APP_UI_GAP_TIGHT, 0);
        }
        tile = state->more_hours;
    }
    weather_hour_row_t *view = &state->hours[index];
    view->date = weather_ui_caption(tile, "", WEATHER_COLOR_MUTED);
    lv_obj_t *row = _weather_forecast_row(tile, true);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(row, 4, 0);
    lv_obj_t *top = _weather_forecast_row(row, false);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW_WRAP);
    view->time = weather_ui_caption(top, "", WEATHER_COLOR_TEXT);
    view->icon = weather_ui_small_icon(top, code);
    view->image_id = app_weather_ui_image_id(code, false);
    view->temperature = weather_ui_text_label(top, APP_THEME_FONT_HEAD);
    view->chance = weather_ui_caption(top, "", WEATHER_COLOR_RAIN);
    lv_obj_t *info = _weather_forecast_row(row, false);
    view->condition = weather_ui_caption(info, "", WEATHER_COLOR_TEXT);
    lv_obj_set_width(view->condition, 0);
    lv_obj_set_flex_grow(view->condition, 1);
    view->rain = weather_ui_caption(info, "", WEATHER_COLOR_MUTED);
    view->detail = _weather_forecast_wrap(row, "", WEATHER_COLOR_MUTED);
}

static void _weather_forecast_hour(weather_hour_row_t *view, const weather_service_hour_t *hour)
{
    char text[80];
    weather_ui_format_time(&hour->forecast_at, "%H:%M", text, sizeof(text));
    app_ui_label_set_text_if(view->time, text[0] ? text : "--:--");
    const uint32_t image_id = app_weather_ui_image_id(hour->condition_code, false);
    if (view->image_id != image_id)
    {
        lv_obj_delete(view->icon);
        view->icon = weather_ui_small_icon(lv_obj_get_parent(view->time), hour->condition_code);
        lv_obj_move_to_index(view->icon, 1);
        view->image_id = image_id;
    }
    snprintf(text, sizeof(text), "%.0f°", hour->temperature_tenths_c / 10.0);
    app_ui_label_set_text_if(view->temperature, text);
    snprintf(text, sizeof(text), "降水 %u%%", (unsigned)hour->precipitation_chance_percent);
    app_ui_label_set_text_if(view->chance, text);
    app_ui_label_set_text_if(view->condition, hour->condition_text[0] ? hour->condition_text : "天气未知");
    snprintf(text, sizeof(text), "%.1f mm", hour->precipitation_tenths_mm / 10.0);
    app_ui_label_set_text_if(view->rain, text);
    snprintf(text, sizeof(text), "湿度 %u%% · %.0f km/h", (unsigned)hour->humidity_percent,
             hour->wind_speed_tenths_kmh / 10.0);
    app_ui_label_set_text_if(view->detail, text);
}

static void _weather_forecast_rows(weather_forecast_state_t *state, uint8_t start, unsigned limit)
{
    const weather_service_hourly_t *hourly = &state->snapshot->hourly;
    char previous[16] = "";
    if (start > 0U)
    {
        weather_ui_format_time(&hourly->items[start - 1U].forecast_at, "%m-%d", previous, sizeof(previous));
    }
    for (uint8_t index = start; index < hourly->count && index < limit; ++index)
    {
        const weather_service_hour_t *hour = &hourly->items[index];
        weather_hour_row_t *view = &state->hours[index];
        if (view->date == NULL)
        {
            _weather_forecast_create_hour(state, index, hour->condition_code);
        }
        char date[16];
        weather_ui_format_time(&hour->forecast_at, "%m-%d", date, sizeof(date));
        const bool new_day = strcmp(previous, date) != 0;
        lv_obj_set_hidden(view->date, !new_day);
        if (new_day)
        {
            app_ui_label_set_text_if(view->date, date);
            snprintf(previous, sizeof(previous), "%s", date);
        }
        _weather_forecast_hour(view, hour);
        state->rendered_hours = index + 1U;
    }
}

static void _weather_forecast_schedule_hours(weather_forecast_state_t *state)
{
    if (state->segment == WEATHER_FORECAST_HOURLY && state->snapshot != NULL &&
            !state->dirty[WEATHER_FORECAST_HOURLY] && state->rendered_hours < state->hour_count)
    {
        if (state->hour_timer != NULL)
        {
            lv_timer_resume(state->hour_timer);
        }
        else
        {
            _weather_forecast_rows(state, state->rendered_hours, state->hour_count);
        }
    }
    else if (state->hour_timer != NULL)
    {
        lv_timer_pause(state->hour_timer);
    }
}

static void _weather_forecast_append_hours(lv_timer_t *timer)
{
    weather_forecast_state_t *state = lv_timer_get_user_data(timer);
    _weather_forecast_rows(state, state->rendered_hours,
                           state->rendered_hours + WEATHER_HOURLY_BATCH_ROWS);
    if (state->rendered_hours >= state->hour_count)
    {
        lv_timer_pause(timer);
    }
}

static void _weather_forecast_hourly(weather_forecast_state_t *state)
{
    lv_obj_t *tile = state->rows[WEATHER_FORECAST_HOURLY];
    const weather_service_snapshot_t *snapshot = state->snapshot;
    const uint8_t count = snapshot != NULL && snapshot->hourly.meta.available ?
                          snapshot->hourly.count : 0U;
    if (state->hour_count != count && (state->hour_count <= 1U || count <= 1U))
    {
        lv_obj_clean(tile);
        memset(state->hours, 0, sizeof(state->hours));
        state->chart = NULL;
        state->series = NULL;
        state->interval = NULL;
        state->scale = NULL;
        state->more_hours = NULL;
        state->rendered_hours = 0U;
    }
    while (state->rendered_hours > count)
    {
        weather_hour_row_t *view = &state->hours[--state->rendered_hours];
        lv_obj_delete(view->date);
        lv_obj_delete(lv_obj_get_parent(view->detail));
        *view = (weather_hour_row_t)
        {
            0
        };
    }
    if (state->more_hours != NULL && count <= WEATHER_HOURLY_INITIAL_ROWS)
    {
        lv_obj_delete(state->more_hours);
        state->more_hours = NULL;
    }
    if (!count)
    {
        state->hour_count = 0U;
        if (!lv_obj_get_child_count(tile))
        {
            _weather_forecast_wrap(tile, "暂无逐小时预报", WEATHER_COLOR_MUTED);
        }
        return;
    }
    const weather_service_hourly_t *hourly = &snapshot->hourly;
    if (hourly->count > 1U)
    {
        _weather_forecast_chart(state, hourly);
    }
    state->hour_count = count;
    _weather_forecast_rows(state, 0U, state->rendered_hours > WEATHER_HOURLY_INITIAL_ROWS ?
                           state->rendered_hours : WEATHER_HOURLY_INITIAL_ROWS);
}

static const char *_weather_forecast_weekday(const char *date)
{
    static const char *const names[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
    static const unsigned offsets[] = {0U, 3U, 2U, 5U, 0U, 3U, 5U, 1U, 4U, 6U, 2U, 4U};
    unsigned year, month, day;
    if (sscanf(date, "%u-%u-%u", &year, &month, &day) != 3 || !month || month > 12U ||
            !day || day > 31U)
    {
        return "日期";
    }
    if (month < 3U)
    {
        --year;
    }
    return names[(year + year / 4U - year / 100U + year / 400U + offsets[month - 1U] + day) % 7U];
}

static void _weather_forecast_day(lv_obj_t *tile, const weather_service_day_t *day,
                                  int32_t low, int32_t high, bool divider)
{
    lv_obj_t *row = _weather_forecast_row(tile, divider);
    lv_obj_t *date = weather_ui_container(row, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(date, 64);
    lv_obj_set_flex_align(date, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    weather_ui_caption(date, _weather_forecast_weekday(day->date), WEATHER_COLOR_TEXT);
    weather_ui_caption(date, day->date + 5, WEATHER_COLOR_MUTED);
    weather_ui_small_icon(date, day->day_condition_code);
    lv_obj_t *summary = _weather_forecast_column(row);
    char text[96];
    const char *daytime = day->day_condition_text[0] ? day->day_condition_text : "--";
    const char *night = day->night_condition_text[0] ? day->night_condition_text : "--";
    bool same = strcmp(daytime, night) == 0;
    snprintf(text, sizeof(text), "%s%s%s", daytime, same ? "" : " / ", same ? "" : night);
    _weather_forecast_wrap(summary, text, WEATHER_COLOR_TEXT);
    lv_obj_t *temperatures = _weather_forecast_row(summary, false);
    snprintf(text, sizeof(text), "%.0f°", day->minimum_temperature_tenths_c / 10.0);
    weather_ui_caption(temperatures, text, WEATHER_COLOR_MUTED);
    lv_obj_t *bar = lv_bar_create(temperatures);
    lv_obj_set_size(bar, 0, 8);
    lv_obj_set_flex_grow(bar, 1);
    lv_bar_set_range(bar, low - 1, high + 1);
    lv_bar_set_mode(bar, LV_BAR_MODE_RANGE);
    lv_bar_set_value(bar, day->maximum_temperature_tenths_c, LV_ANIM_OFF);
    lv_bar_set_start_value(bar, day->minimum_temperature_tenths_c, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(bar, lv_color_hex(WEATHER_COLOR_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_hex(WEATHER_COLOR_SUN), LV_PART_INDICATOR);
    app_ui_make_passive(bar, false);
    snprintf(text, sizeof(text), "%.0f°", day->maximum_temperature_tenths_c / 10.0);
    weather_ui_caption(temperatures, text, WEATHER_COLOR_SUN);
    lv_obj_t *details = _weather_forecast_row(summary, false);
    lv_obj_set_flex_flow(details, LV_FLEX_FLOW_ROW_WRAP);
    snprintf(text, sizeof(text), "降水 %.1f mm", day->precipitation_tenths_mm / 10.0);
    weather_ui_caption(details, text, WEATHER_COLOR_MUTED);
    snprintf(text, sizeof(text), "UV %u", (unsigned)day->uv_index);
    weather_ui_caption(details, text, WEATHER_COLOR_MUTED);
}

static void _weather_forecast_daily(lv_obj_t *tile, const weather_service_snapshot_t *snapshot)
{
    if (snapshot == NULL || !snapshot->daily.meta.available || !snapshot->daily.count)
    {
        _weather_forecast_wrap(tile, "暂无 7 天预报", WEATHER_COLOR_MUTED);
        return;
    }
    const weather_service_daily_t *daily = &snapshot->daily;
    int32_t low, high;
    weather_ui_week_range(daily, &low, &high);
    for (uint8_t index = 0; index < daily->count; ++index)
    {
        _weather_forecast_day(tile, &daily->items[index], low, high, index != 0U);
    }
}

static void _weather_forecast_prepare(weather_forecast_state_t *state, unsigned index)
{
    if (index >= WEATHER_FORECAST_COUNT || !state->dirty[index])
    {
        return;
    }
    state->dirty[index] = false;
    lv_obj_t *tile = state->tiles[index];
    const int32_t position = lv_obj_get_scroll_y(tile);
    if (index == WEATHER_FORECAST_HOURLY)
    {
        _weather_forecast_hourly(state);
    }
    else
    {
        lv_obj_t *rows = state->rows[index];
        lv_obj_clean(rows);
        if (index == WEATHER_FORECAST_CURRENT)
        {
            _weather_forecast_now(rows, state->snapshot);
        }
        else
        {
            _weather_forecast_daily(rows, state->snapshot);
        }
    }
    if (position > 0)
    {
        lv_obj_update_layout(tile);
        lv_obj_scroll_to_y(tile, position, LV_ANIM_OFF);
    }
}

static void _weather_forecast_visible_tiles(weather_forecast_state_t *state)
{
    const int32_t width = lv_obj_get_content_width(state->tileview);
    const int32_t offset = lv_obj_get_scroll_x(state->tileview);
    if (width <= 0 || offset < 0)
    {
        return;
    }
    const unsigned first = (unsigned)(offset / width);
    _weather_forecast_prepare(state, first);
    if (offset % width != 0)
    {
        _weather_forecast_prepare(state, first + 1U);
    }
}

static void _weather_forecast_scroll(lv_event_t *event)
{
    _weather_forecast_visible_tiles(lv_event_get_user_data(event));
}

static void _weather_forecast_tick(lv_timer_t *timer)
{
    weather_forecast_state_t *state = lv_timer_get_user_data(timer);
    weather_ui_sky_detail(&state->sky, state->snapshot);
}

static void _weather_forecast_sync(weather_forecast_state_t *state)
{
    const uint32_t changes = weather_ui_sync_snapshot(&state->snapshot, NULL);
    weather_ui_sky_detail(&state->sky, state->snapshot);
    state->dirty[WEATHER_FORECAST_CURRENT] |= (changes & WEATHER_SERVICE_DATA_CURRENT) != 0U;
    state->dirty[WEATHER_FORECAST_HOURLY] |= (changes & WEATHER_SERVICE_DATA_HOURLY) != 0U;
    state->dirty[WEATHER_FORECAST_DAILY] |= (changes & WEATHER_SERVICE_DATA_DAILY) != 0U;
}

static void _weather_forecast_render(weather_forecast_state_t *state)
{
    _weather_forecast_prepare(state, state->segment);
    _weather_forecast_schedule_hours(state);
    _weather_forecast_status(state);
}

static void _weather_forecast_select(weather_forecast_state_t *state, weather_forecast_segment_t segment)
{
    state->segment = segment;
    _weather_forecast_render(state);
    for (unsigned index = 0; index < WEATHER_FORECAST_COUNT; ++index)
    {
        app_ui_chip_set_selected(state->buttons[index], index == segment);
        lv_obj_set_style_text_color(lv_obj_get_child(state->buttons[index], 0),
                                    lv_color_hex(index == segment ? WEATHER_COLOR_TEXT : WEATHER_COLOR_MUTED), 0);
    }
    lv_tileview_set_tile_by_index(state->tileview, segment, 0, LV_ANIM_OFF);
}

static void _weather_forecast_segment_event(lv_event_t *event)
{
    weather_forecast_state_t *state = lv_event_get_user_data(event);
    for (unsigned index = 0; index < WEATHER_FORECAST_COUNT; ++index)
    {
        if (state->buttons[index] == lv_event_get_target_obj(event))
        {
            _weather_forecast_select(state, index);
            return;
        }
    }
}

static void _weather_forecast_tile_event(lv_event_t *event)
{
    weather_forecast_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *active = lv_tileview_get_tile_active(state->tileview);
    for (unsigned index = 0; index < WEATHER_FORECAST_COUNT; ++index)
    {
        if (state->tiles[index] == active && state->segment != index)
        {
            _weather_forecast_select(state, index);
            return;
        }
    }
}

static void _weather_forecast_event(event_bus_msg_id_t msg_id, uint32_t sub_type,
                                    const void *payload, size_t payload_size, void *user_data)
{
    weather_forecast_state_t *state = user_data;
    if (state->page.root != NULL && weather_ui_is_snapshot_event(msg_id, sub_type, payload, payload_size))
    {
        _weather_forecast_sync(state);
        _weather_forecast_render(state);
        _weather_forecast_visible_tiles(state);
    }
}

static void _weather_forecast_intent(const app_manager_page_context_t *context)
{
    weather_forecast_state_t *state = context->state;
    const app_manager_typed_blob_t *args = context->arguments;
    state->segment = WEATHER_FORECAST_CURRENT;
    if (args != NULL && args->version == APP_MANAGER_TYPED_BLOB_VERSION &&
            args->size == sizeof(uint8_t) && args->payload[0] == 1U)
    {
        if (args->type == APP_WEATHER_OPEN_HOURLY)
        {
            state->segment = WEATHER_FORECAST_HOURLY;
        }
        else if (args->type == WEATHER_OPEN_DAILY)
        {
            state->segment = WEATHER_FORECAST_DAILY;
        }
    }
    if (state->tileview != NULL)
    {
        _weather_forecast_select(state, state->segment);
    }
}

static void _weather_forecast_mount(const app_manager_page_context_t *context)
{
    weather_forecast_state_t *state = context->state;
    app_ui_page_create_task(&state->page, NULL, APP_UI_PAGE_FOCUS);
    lv_obj_set_style_pad_top(state->page.header,
                             app_ui_safe_edge(APP_UI_SAFE_TOP, APP_UI_GAP_TIGHT), 0);
    weather_ui_sky_create(&state->sky, &state->page, false, _weather_forecast_tick, state);
    lv_obj_t *content = state->page.content;
    lv_obj_set_scroll_dir(content, LV_DIR_NONE);
    app_ui_make_passive(content, false);
    lv_obj_set_style_pad_ver(content, 4, 0);
    app_ui_apply_safe_padding(content, false, false, true);
    lv_obj_set_style_pad_row(content, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *segments = app_ui_chip_row_create(state->page.header_text);
    lv_obj_set_style_bg_color(segments, lv_color_hex(WEATHER_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(segments, LV_OPA_60, 0);
    static const char *const titles[] = {"实况", "逐小时", "7 天"};
    for (unsigned index = 0; index < WEATHER_FORECAST_COUNT; ++index)
    {
        state->buttons[index] = app_ui_chip_create(segments, titles[index],
            _weather_forecast_segment_event, state);
        lv_obj_t *button = state->buttons[index];
        lv_obj_set_style_bg_color(button, lv_color_hex(WEATHER_COLOR_SURFACE_HI), LV_STATE_CHECKED);
        lv_obj_set_style_border_color(button, lv_color_hex(WEATHER_COLOR_RAIN), LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(button, lv_color_hex(WEATHER_COLOR_TRACK), LV_STATE_PRESSED);
    }
    state->tileview = lv_tileview_create(content);
    lv_obj_set_size(state->tileview, LV_PCT(100), 0);
    lv_obj_set_flex_grow(state->tileview, 1);
    lv_obj_set_scrollbar_mode(state->tileview, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(state->tileview, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(state->tileview, 0, 0);
    lv_obj_set_style_anim_duration(state->tileview, 150, 0);
    for (uint8_t index = 0; index < WEATHER_FORECAST_COUNT; ++index)
    {
        lv_dir_t direction = index == 0 ? LV_DIR_RIGHT :
                             index == WEATHER_FORECAST_DAILY ? LV_DIR_LEFT : LV_DIR_HOR;
        lv_obj_t *tile = lv_tileview_add_tile(state->tileview, index, 0, direction);
        lv_obj_set_style_bg_opa(tile, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 4, 0);
        lv_obj_set_style_pad_row(tile, index == WEATHER_FORECAST_CURRENT ? 4 : APP_UI_GAP_TIGHT, 0);
        lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_scroll_dir(tile, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(tile, LV_SCROLLBAR_MODE_AUTO);
        state->tiles[index] = tile;
        state->source[index] = _weather_forecast_wrap(tile, "和风天气", WEATHER_COLOR_MUTED);
        state->status[index] = _weather_forecast_wrap(tile, "", WEATHER_COLOR_MUTED);
        lv_obj_set_hidden(state->status[index], true);
        state->rows[index] = weather_ui_container(tile, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(state->rows[index],
                                 index == WEATHER_FORECAST_CURRENT ? 4 : APP_UI_GAP_TIGHT, 0);
    }
    lv_obj_add_event_cb(state->tileview, _weather_forecast_tile_event, LV_EVENT_VALUE_CHANGED, state);
    lv_obj_add_event_cb(state->tileview, _weather_forecast_scroll, LV_EVENT_SCROLL, state);
    state->hour_timer = app_ui_timer_create_passive(_weather_forecast_append_hours,
        WEATHER_HOURLY_BATCH_MS, state);
}

static void _weather_forecast_resume(const app_manager_page_context_t *context)
{
    weather_forecast_state_t *state = context->state;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        esp_err_t result = event_bus_subscribe(WEATHER_SERVICE_MSG,
                                               WEATHER_SERVICE_MSG_SUB_TYPE_SNAPSHOT,
                                               _weather_forecast_event, state, EVENT_BUS_DISPATCH_UI,
                                               &state->subscription);
        if (result != ESP_OK)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
            LOG_W("weather subscription failed: %s", esp_err_to_name(result));
        }
    }
    _weather_forecast_sync(state);
    _weather_forecast_select(state, state->segment);
    weather_ui_clock_set_active(&state->sky, true);
}

static esp_err_t _weather_forecast_pause(const app_manager_page_context_t *context)
{
    weather_forecast_state_t *state = context->state;
    weather_ui_clock_set_active(&state->sky, false);
    if (state->hour_timer != NULL)
    {
        lv_timer_pause(state->hour_timer);
    }
    esp_err_t result = weather_ui_unsubscribe(&state->subscription);
    weather_ui_release_snapshot(&state->snapshot);
    return result;
}

static void _weather_forecast_unmount(const app_manager_page_context_t *context)
{
    weather_forecast_state_t *state = context->state;
    if (state->hour_timer != NULL)
    {
        lv_timer_delete(state->hour_timer);
    }
    weather_ui_release_snapshot(&state->snapshot);
    weather_ui_page_destroy(&state->sky, &state->page);
    *state = (weather_forecast_state_t)
    {
        .subscription = state->subscription, .segment = state->segment
    };
}

static const app_manager_page_ops_t s_weather_forecast_ops =
{
    .start = _weather_forecast_intent,
    .new_intent = _weather_forecast_intent,
    .mount = _weather_forecast_mount,
    .resume = _weather_forecast_resume,
    .pause = _weather_forecast_pause,
    .unmount = _weather_forecast_unmount,
};

const app_manager_page_definition_t weather_forecast_page_definition =
{
    .ops = &s_weather_forecast_ops,
    .memory_size = sizeof(weather_forecast_state_t),
};
