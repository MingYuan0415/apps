#define DBG_TAG "weather_root"
#include "mt_log.h"

#include "weather_app_internal.h"
#include "apps_weather_alerts.h"
#include "apps_weather_location.h"
#include "time_service.h"
#include "weather_background.h"
#include "weather_theme.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define WEATHER_PREVIEW_HOURS 4U

typedef struct weather_preview
{
    lv_obj_t *column;
    lv_obj_t *time;
    lv_obj_t *image;
    lv_obj_t *fallback;
    lv_obj_t *temperature;
    uint32_t icon;
} weather_preview_t;

typedef struct weather_root_state
{
    app_ui_page_t page;
    app_ui_pull_refresh_t pull;
    weather_background_t background;
    weather_sky_selection_t sky;
    lv_obj_t *summary;
    lv_obj_t *arrow;
    lv_obj_t *condition;
    lv_obj_t *temperature;
    lv_obj_t *image;
    lv_obj_t *fallback;
    lv_obj_t *range;
    lv_obj_t *alert;
    lv_obj_t *alert_icon;
    lv_obj_t *alert_title;
    lv_obj_t *alert_count;
    lv_obj_t *notice;
    lv_obj_t *notice_text;
    lv_obj_t *hourly;
    lv_obj_t *hour_note;
    lv_obj_t *hours;
    weather_preview_t preview[WEATHER_PREVIEW_HOURS];
    uint32_t current_icon;
    lv_obj_t *daily;
    lv_obj_t *week;
    lv_obj_t *metrics;
    lv_obj_t *humidity;
    lv_obj_t *rain;
    lv_obj_t *wind;
    lv_obj_t *empty;
    lv_obj_t *wifi;
    const weather_service_snapshot_t *snapshot;
    event_bus_sub_handle_t subscription;
    lv_timer_t *preview_timer;
    time_t preview_time;
    int64_t next_hour;
    int64_t next_alert;
    bool previous_location;
    bool sky_valid;
    bool retry_cache;
} weather_root_state_t;

_Static_assert(sizeof(weather_root_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Weather root state exceeds the lifecycle arena slot");
_Static_assert(sizeof(weather_service_event_t) <= 256U,
               "Weather event exceeds the Event Bus payload limit");

static void _weather_root_forecast(lv_event_t *event)
{
    const uintptr_t type = (uintptr_t)lv_event_get_user_data(event);
    if (type == 0U)
    {
        app_ui_request_open_page(APP_MANAGER_ID_WEATHER, WEATHER_PAGE_FORECAST);
        return;
    }
    const app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_WEATHER,
        .page_id = WEATHER_PAGE_FORECAST,
        .has_arguments = true,
        .arguments =
        {
            .version = APP_MANAGER_TYPED_BLOB_VERSION,
            .type = type,
            .size = sizeof(uint8_t),
            .payload = {1U},
        },
    };
    esp_err_t result = app_manager_navigate_async(&request, NULL, NULL);
    if (result != ESP_OK)
    {
        LOG_W("open forecast: %s", esp_err_to_name(result));
    }
}

static void _weather_root_alerts(lv_event_t *event)
{
    (void)event;
    app_ui_request_open_page(APP_MANAGER_ID_WEATHER, WEATHER_PAGE_ALERTS);
}

static void _weather_root_wifi(lv_event_t *event)
{
    (void)event;
    app_ui_request_open_page(APP_MANAGER_ID_SETTINGS, APP_MANAGER_ID_SETTINGS_WIFI);
}

static lv_obj_t *_weather_root_row(lv_obj_t *parent)
{
    lv_obj_t *row = weather_ui_container(parent, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    return row;
}

static lv_obj_t *_weather_root_link(lv_obj_t *parent, const char *title)
{
    lv_obj_t *label = weather_ui_text_label(parent, APP_THEME_FONT_BODY);
    lv_label_set_text(label, title);
    lv_obj_t *note = weather_ui_caption(parent, "", WEATHER_COLOR_MUTED);
    lv_obj_set_width(note, 0);
    lv_obj_set_flex_grow(note, 1);
    lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_RIGHT, 0);
    weather_ui_symbol(parent, LV_SYMBOL_RIGHT, WEATHER_COLOR_RAIN);
    return note;
}

static void _weather_root_create_summary(weather_root_state_t *state, lv_obj_t *parent)
{
    state->summary = weather_ui_action(parent, LV_FLEX_FLOW_COLUMN, _weather_root_forecast, NULL);
    lv_obj_set_style_bg_opa(state->summary, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(state->summary, 0, 0);
    lv_obj_set_style_pad_row(state->summary, 4, 0);
    lv_obj_t *row = _weather_root_row(state->summary);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *visual = lv_obj_create(row);
    lv_obj_remove_style_all(visual);
    lv_obj_set_size(visual, 112, 112);
    app_ui_make_passive(visual, false);
    state->image = lv_image_create(visual);
    lv_obj_set_size(state->image, 112, 112);
    app_ui_make_passive(state->image, false);
    state->fallback = weather_ui_symbol(visual, LV_SYMBOL_IMAGE, WEATHER_COLOR_MUTED);
    lv_obj_center(state->fallback);
    lv_obj_t *values = weather_ui_container(row, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(values, 0);
    lv_obj_set_flex_grow(values, 1);
    lv_obj_set_flex_align(values, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    state->temperature = weather_ui_text_label(values, APP_THEME_FONT_TITLE);
    state->condition = weather_ui_text_label(values, APP_THEME_FONT_HEAD);
    lv_obj_set_width(state->condition, LV_PCT(100));
    lv_obj_set_style_text_align(state->condition, LV_TEXT_ALIGN_CENTER, 0);
    state->arrow = weather_ui_symbol(row, LV_SYMBOL_RIGHT, WEATHER_COLOR_MUTED);
    state->range = weather_ui_caption(state->summary, "", WEATHER_COLOR_MUTED);
    lv_obj_set_width(state->range, LV_PCT(100));
    lv_obj_set_style_text_align(state->range, LV_TEXT_ALIGN_CENTER, 0);
}

static void _weather_root_style_card_pressed(lv_obj_t *card,
        const weather_palette_t *palette)
{
    if (card == NULL || palette == NULL)
    {
        return;
    }
    lv_obj_set_style_bg_color(card, lv_color_hex(palette->panel_pressed),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_STATE_PRESSED);
}

static void _weather_root_style_card(lv_obj_t *card, const weather_palette_t *palette)
{
    if (card == NULL || palette == NULL)
    {
        return;
    }
    lv_obj_set_style_radius(card, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(palette->scrim), 0);
    lv_obj_set_style_bg_opa(card, WEATHER_SKY_CARD_OPA, 0);
    _weather_root_style_card_pressed(card, palette);
}

static lv_obj_t *_weather_root_metric(lv_obj_t *row, const char *name)
{
    lv_obj_t *pair = weather_ui_container(row, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(pair, LV_SIZE_CONTENT);
    lv_obj_set_flex_align(pair, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    weather_ui_caption(pair, name, WEATHER_COLOR_MUTED);
    return weather_ui_caption(pair, "", WEATHER_COLOR_TEXT);
}

static int32_t _weather_root_alert_height(weather_root_state_t *state, bool truncated)
{
    const int32_t line_height =
        lv_font_get_line_height(app_ui_font(APP_THEME_FONT_SMALL));
    int32_t content_height = line_height * (truncated ? 2 : 1);
    lv_obj_update_layout(state->alert);
    const uint32_t child_count = lv_obj_get_child_count(state->alert);
    for (uint32_t index = 0U; index < child_count; ++index)
    {
        const int32_t child_height =
            lv_obj_get_height(lv_obj_get_child(state->alert, (int32_t)index));
        if (child_height > content_height)
        {
            content_height = child_height;
        }
    }
    const int32_t height = content_height + 2 * APP_UI_GAP_TIGHT;
    return height > APP_UI_CHIP_HEIGHT ? height : APP_UI_CHIP_HEIGHT;
}

static void _weather_root_create_outlook(weather_root_state_t *state, lv_obj_t *parent)
{
    state->alert = weather_ui_action(parent, LV_FLEX_FLOW_ROW, _weather_root_alerts, NULL);
    lv_obj_set_style_pad_column(state->alert, 4, 0);
    lv_obj_set_style_pad_hor(state->alert, APP_UI_GAP_TIGHT, 0);
    state->alert_icon = weather_ui_symbol(state->alert, LV_SYMBOL_WARNING, WEATHER_COLOR_WARNING);
    state->alert_title = weather_ui_caption(state->alert, "", WEATHER_COLOR_TEXT);
    lv_obj_set_width(state->alert_title, 0);
    lv_obj_set_flex_grow(state->alert_title, 1);
    state->alert_count = weather_ui_caption(state->alert, "", WEATHER_COLOR_WARNING);
    weather_ui_symbol(state->alert, LV_SYMBOL_RIGHT, WEATHER_COLOR_MUTED);
    lv_obj_set_height(state->alert, APP_UI_CHIP_HEIGHT);
    state->hourly = weather_ui_action(parent, LV_FLEX_FLOW_COLUMN, _weather_root_forecast,
                                      (void *)APP_WEATHER_OPEN_HOURLY);
    lv_obj_t *heading = _weather_root_row(state->hourly);
    lv_obj_set_style_pad_column(heading, APP_UI_GAP_TIGHT, 0);
    state->hour_note = _weather_root_link(heading, "逐小时");
    state->hours = _weather_root_row(state->hourly);
    for (unsigned index = 0; index < WEATHER_PREVIEW_HOURS; ++index)
    {
        weather_preview_t *preview = &state->preview[index];
        lv_obj_t *column = weather_ui_container(state->hours, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
        preview->column = column;
        lv_obj_set_width(column, 0);
        lv_obj_set_flex_grow(column, 1);
        lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        preview->time = weather_ui_caption(column, "", WEATHER_COLOR_MUTED);
        preview->image = lv_image_create(column);
        app_ui_make_passive(preview->image, false);
        lv_obj_set_size(preview->image, 40, 40);
        preview->fallback = weather_ui_symbol(column, LV_SYMBOL_IMAGE, WEATHER_COLOR_RAIN);
        lv_obj_set_size(preview->fallback, 40, 40);
        lv_obj_set_style_text_align(preview->fallback, LV_TEXT_ALIGN_CENTER, 0);
        preview->temperature = weather_ui_caption(column, "", WEATHER_COLOR_TEXT);
        lv_obj_set_hidden(column, true);
    }
    state->daily = weather_ui_action(parent, LV_FLEX_FLOW_ROW, _weather_root_forecast,
                                     (void *)WEATHER_OPEN_DAILY);
    /* A content-sized height makes LVGL clamp flex track placement to START;
     * the fixed single-row card needs an explicit height to center its text. */
    lv_obj_set_height(state->daily, APP_UI_CHIP_HEIGHT);
    state->week = _weather_root_link(state->daily, "7 天预报");
    state->metrics = _weather_root_row(parent);
    lv_obj_set_flex_flow(state->metrics, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(state->metrics, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_all(state->metrics, APP_UI_GAP_TIGHT, 0);
    state->humidity = _weather_root_metric(state->metrics, "湿度");
    state->rain = _weather_root_metric(state->metrics, "降水");
    state->wind = _weather_root_metric(state->metrics, "风速");
    state->notice = weather_ui_container(parent, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state->notice, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_ver(state->notice, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_hor(state->notice, APP_UI_GAP, 0);
    state->notice_text = weather_ui_caption(state->notice, "", WEATHER_COLOR_MUTED);
    lv_obj_set_width(state->notice_text, LV_PCT(100));
    lv_obj_set_style_text_align(state->notice_text, LV_TEXT_ALIGN_CENTER, 0);
}

static void _weather_root_format_updated(
    const weather_service_dataset_meta_t *meta, char *output,
    size_t output_size)
{
    const weather_service_time_t *time = &meta->updated_at;
    if (time->epoch_seconds <= 0)
    {
        time = &meta->fetched_at;
    }
    weather_ui_format_time(time, "更新于%y/%m/%d-%H:%M:%S", output,
                           output_size);
}

static void _weather_root_set_status(weather_root_state_t *state, const char *text,
                                     app_ui_status_t status)
{
    lv_obj_t *subtitle = state->page.subtitle;
    if (status == APP_UI_STATUS_NEUTRAL)
    {
        const weather_palette_t *palette = weather_theme_palette(state->sky.family, state->sky.phase);
        lv_obj_set_style_text_color(subtitle, lv_color_hex(palette->sky_soft_ink), 0);
        app_ui_label_set_text_if(subtitle, text);
        return;
    }
    app_ui_set_status_text(subtitle, text, status);
}

static void _weather_root_status(weather_root_state_t *state, const weather_service_current_t *current)
{
    weather_service_status_snapshot_t status = {0};
    const bool available = weather_service_get_status(&status) == ESP_OK;
    const char *message = available ? weather_ui_state_short_text(status.state) : "服务不可用";
    app_ui_status_t color = available ? weather_ui_state_color(status.state) : APP_UI_STATUS_ERROR;
    char text[96];
    if (message[0])
    {
        snprintf(text, sizeof(text), "%s", message);
    }
    else
    {
        char updated[40] = "";
        if (current != NULL)
        {
            _weather_root_format_updated(&current->meta, updated, sizeof(updated));
        }
        if (updated[0])
        {
            snprintf(text, sizeof(text), "%s", updated);
        }
        else
        {
            snprintf(text, sizeof(text), "%s",
                     current != NULL ? "已更新" : "暂无实况数据");
        }
        const bool outdated = current != NULL &&
                              (current->meta.expired || current->meta.stale ||
                               state->previous_location);
        const bool location_reused = state->snapshot != NULL &&
                                     state->snapshot->location.reused;
        color = (outdated || location_reused) ? APP_UI_STATUS_WARNING :
                APP_UI_STATUS_NEUTRAL;
    }
    _weather_root_set_status(state, text, color);
    const bool offline = available && status.state == WEATHER_SERVICE_STATE_WAITING_NETWORK;
    lv_obj_set_hidden(state->wifi, !offline || current != NULL ||
                      !app_manager_builtin_has_app(APP_MANAGER_ID_SETTINGS));
    const char *hint = "稍后下拉刷新";
    if (offline)
    {
        hint = "连接 Wi-Fi 后刷新";
    }
    else if (available && (status.state == WEATHER_SERVICE_STATE_LOCATING ||
                           status.state == WEATHER_SERVICE_STATE_UPDATING))
    {
        hint = "正在获取天气数据";
    }
    else if (available && status.state == WEATHER_SERVICE_STATE_UNCONFIGURED)
    {
        hint = "天气服务尚未配置";
    }
    app_ui_label_set_text_if(state->empty, hint);
    if (!available || (status.state != WEATHER_SERVICE_STATE_LOCATING &&
                       status.state != WEATHER_SERVICE_STATE_UPDATING))
    {
        app_ui_pull_refresh_set_refreshing(&state->pull, false);
    }
}

static void _weather_root_sky_update(weather_root_state_t *state, const weather_service_current_t *current,
                                     const struct tm *local, bool retry_cache)
{
    weather_sky_selection_t selection;
    weather_theme_resolve(current != NULL ? current->condition_code : 0U,
                          current != NULL, state->previous_location,
                          current != NULL && (current->meta.stale || current->meta.expired),
                          local != NULL ? local->tm_hour : 0, local != NULL, &selection);
    if (state->sky_valid && memcmp(&selection, &state->sky, sizeof(selection)) == 0 &&
            (state->background.root == NULL ||
             (state->background.width == lv_obj_get_width(state->background.root) &&
              state->background.height == lv_obj_get_height(state->background.root))))
    {
        if (retry_cache && state->background.cache.data == NULL)
        {
            weather_background_apply(&state->background, &selection);
        }
        return;
    }
    state->sky = selection;
    state->sky_valid = true;
    const weather_palette_t *palette = weather_theme_palette(selection.family, selection.phase);
    weather_background_apply(&state->background, &selection);

    lv_obj_set_style_text_color(state->page.title, lv_color_hex(palette->hero_ink), 0);
    lv_obj_set_style_bg_color(state->summary, lv_color_hex(palette->panel_pressed),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(state->summary, WEATHER_SKY_SUMMARY_PRESSED_OPA,
                            LV_STATE_PRESSED);
    _weather_root_style_card_pressed(state->alert, palette);
    _weather_root_style_card(state->hourly, palette);
    _weather_root_style_card(state->daily, palette);
    _weather_root_style_card(state->metrics, palette);
    _weather_root_style_card(state->wifi, palette);
    _weather_root_style_card(state->notice, palette);

    lv_obj_set_style_text_color(state->temperature, lv_color_hex(palette->hero_ink), 0);
    lv_obj_set_style_text_color(state->condition, lv_color_hex(palette->hero_ink), 0);
    lv_obj_set_style_text_color(state->range, lv_color_hex(palette->sky_soft_ink), 0);
    lv_obj_set_style_text_color(state->arrow, lv_color_hex(palette->sky_soft_ink), 0);
    lv_obj_set_style_text_color(state->fallback, lv_color_hex(palette->sky_soft_ink), 0);
    lv_obj_set_style_text_color(state->empty, lv_color_hex(palette->sky_soft_ink), 0);
}

static void _weather_root_current(weather_root_state_t *state, const weather_service_current_t *current,
                                  const weather_service_daily_t *daily)
{
    const bool interactive = current != NULL && !state->previous_location;
    lv_obj_set_clickable(state->summary, interactive);
    lv_obj_set_hidden(state->arrow, !interactive);
    lv_obj_set_hidden(state->empty, current != NULL);
    lv_obj_set_hidden(state->metrics, current == NULL);
    lv_obj_set_hidden(state->range, current == NULL);
    const uint16_t code = current != NULL ? current->condition_code : 0U;
    const uint32_t icon = app_weather_ui_image_id(code, false);
    if (icon != state->current_icon)
    {
        lv_obj_set_hidden(state->fallback, app_weather_ui_set_image(state->image, code, false));
        state->current_icon = icon;
    }
    if (current == NULL)
    {
        app_ui_label_set_text_if(state->temperature, "--°");
        app_ui_label_set_text_if(state->condition, "暂无天气");
        return;
    }
    char value[96];
    snprintf(value, sizeof(value), "%.0f°", current->temperature_tenths_c / 10.0);
    lv_obj_set_style_text_font(state->temperature, app_ui_font(current->temperature_tenths_c <= -995 ?
            APP_THEME_FONT_HUGE : APP_THEME_FONT_TITLE), 0);
    app_ui_label_set_text_if(state->temperature, value);
    app_ui_label_set_text_if(state->condition, current->condition_text[0] ? current->condition_text : "天气未知");
    snprintf(value, sizeof(value), "体感%.0f°", current->feels_like_tenths_c / 10.0);
    if (daily != NULL && !daily->meta.stale && !daily->meta.expired)
    {
        char date[16];
        weather_ui_format_time(&current->observed_at, "%Y-%m-%d", date, sizeof(date));
        for (uint8_t index = 0; date[0] && index < daily->count; ++index)
        {
            const weather_service_day_t *day = &daily->items[index];
            if (strcmp(day->date, date) == 0)
            {
                const size_t used = strlen(value);
                snprintf(value + used, sizeof(value) - used, "  高%.0f°  低%.0f°",
                         day->maximum_temperature_tenths_c / 10.0,
                         day->minimum_temperature_tenths_c / 10.0);
                break;
            }
        }
    }
    app_ui_label_set_text_if(state->range, value);
    snprintf(value, sizeof(value), "%u%%", (unsigned)current->humidity_percent);
    app_ui_label_set_text_if(state->humidity, value);
    snprintf(value, sizeof(value), "%.1f mm", current->precipitation_tenths_mm / 10.0);
    app_ui_label_set_text_if(state->rain, value);
    snprintf(value, sizeof(value), "%.0f km/h", current->wind_speed_tenths_kmh / 10.0);
    app_ui_label_set_text_if(state->wind, value);
}

static void _weather_root_warnings(weather_root_state_t *state, const weather_service_alerts_t *alerts)
{
    const weather_palette_t *palette = weather_theme_palette(state->sky.family, state->sky.phase);
    state->next_alert = 0;
    const bool alerts_unusable = alerts != NULL &&
                                 (!alerts->meta.available ||
                                  alerts->meta.expired || alerts->meta.stale);
    const bool present = alerts != NULL && alerts->count > 0U &&
                         !alerts_unusable;
    lv_obj_set_hidden(state->alert, !present);
    lv_obj_set_hidden(state->notice, present || state->previous_location ||
                      (alerts == NULL && (state->snapshot == NULL || !state->snapshot->current.meta.available)));
    if (present)
    {
        const apps_weather_alert_summary_t summary = apps_weather_alert_summary(alerts, state->preview_time);
        const bool active = summary.count > 0U;
        state->next_alert = summary.next_change;
        lv_obj_set_hidden(state->alert_icon, !active);
        lv_obj_set_style_bg_color(state->alert, lv_color_hex(active ? APP_UI_COLOR_WARNING_TINT :
                palette->scrim), 0);
        lv_obj_set_style_bg_opa(state->alert, active ? LV_OPA_COVER : WEATHER_SKY_CARD_OPA, 0);
        lv_obj_set_style_text_color(state->alert_count, lv_color_hex(active ? WEATHER_COLOR_WARNING :
                WEATHER_COLOR_MUTED), 0);
        lv_label_set_text(state->alert_title, active ? summary.title : "预警记录");
        lv_label_set_text_fmt(state->alert_count, "%u 条%s",
                              active ? summary.count : (unsigned)alerts->count,
                              alerts->truncated ? "\n已截断" : "");
        lv_obj_set_height(state->alert,
                          _weather_root_alert_height(state, alerts->truncated));
        return;
    }
    app_ui_set_status_text(state->notice_text,
                           alerts != NULL && !alerts_unusable ?
                           "当前无气象预警" : "预警数据暂不可用",
                           alerts_unusable ? APP_UI_STATUS_WARNING :
                           APP_UI_STATUS_NEUTRAL);
}

static void _weather_root_hours(weather_root_state_t *state, const weather_service_hourly_t *hourly)
{
    state->next_hour = 0;
    lv_obj_set_hidden(state->hourly, hourly == NULL);
    if (hourly == NULL)
    {
        return;
    }
    unsigned count = 0U;
    unsigned peak = 0U;
    for (uint8_t index = 0; !hourly->meta.expired && index < hourly->count &&
            count < WEATHER_PREVIEW_HOURS; ++index)
    {
        const weather_service_hour_t *hour = &hourly->items[index];
        if (hour->forecast_at.epoch_seconds <= state->preview_time)
        {
            continue;
        }
        if (count == 0U)
        {
            state->next_hour = hour->forecast_at.epoch_seconds;
        }
        weather_preview_t *preview = &state->preview[count];
        lv_obj_set_hidden(preview->column, false);
        char text[16];
        weather_ui_format_time(&hour->forecast_at, "%H时", text, sizeof(text));
        app_ui_label_set_text_if(preview->time, text);
        const uint32_t icon = app_weather_ui_image_id(hour->condition_code, true);
        if (preview->icon != icon)
        {
            lv_obj_set_hidden(preview->fallback, app_weather_ui_set_image(preview->image,
                    hour->condition_code, true));
            preview->icon = icon;
        }
        snprintf(text, sizeof(text), "%.0f°", hour->temperature_tenths_c / 10.0);
        app_ui_label_set_text_if(preview->temperature, text);
        if (hour->precipitation_chance_percent > peak)
        {
            peak = hour->precipitation_chance_percent;
        }
        ++count;
    }
    for (unsigned index = count; index < WEATHER_PREVIEW_HOURS; ++index)
    {
        lv_obj_set_hidden(state->preview[index].column, true);
    }
    lv_obj_set_hidden(state->hours, count == 0U);
    if (count == 0U)
    {
        app_ui_set_status_text(state->hour_note, "时段已过",
                               APP_UI_STATUS_NEUTRAL);
        return;
    }
    char text[40];
    snprintf(text, sizeof(text), "最高降水率 %u%%", peak);
    app_ui_set_status_text(state->hour_note, text, APP_UI_STATUS_NEUTRAL);
}

static void _weather_root_previews(weather_root_state_t *state, uint32_t changes, bool retry_cache)
{
    const weather_service_snapshot_t *snapshot = state->snapshot;
    const weather_service_current_t *current = snapshot != NULL && snapshot->current.meta.available ?
        &snapshot->current : NULL;
    struct tm local;
    const bool valid = time_service_get_local(&local) == ESP_OK;
    _weather_root_sky_update(state, current, valid ? &local : NULL, retry_cache);
    const time_t now = valid ? mktime(&local) : 0;
    const bool clock_reset = now < state->preview_time || (now > 0 && state->preview_time <= 0);
    state->preview_time = now;
    if (state->previous_location)
    {
        snapshot = NULL;
    }
    const weather_service_alerts_t *alerts = snapshot != NULL && snapshot->alerts.meta.available ?
        &snapshot->alerts : NULL;
    const weather_service_hourly_t *hourly = snapshot != NULL && snapshot->hourly.meta.available &&
        snapshot->hourly.count ? &snapshot->hourly : NULL;
    if ((changes & (WEATHER_SERVICE_DATA_ALERTS | WEATHER_SERVICE_DATA_CURRENT)) ||
            (alerts != NULL && alerts->count &&
             (clock_reset || (state->next_alert && now >= state->next_alert))))
    {
        _weather_root_warnings(state, alerts);
    }
    if ((changes & WEATHER_SERVICE_DATA_HOURLY) ||
            (hourly != NULL && !hourly->meta.expired &&
             (clock_reset || (state->next_hour && now >= state->next_hour))))
    {
        _weather_root_hours(state, hourly);
    }
}

static void _weather_root_preview_tick(lv_timer_t *timer)
{
    _weather_root_previews(lv_timer_get_user_data(timer), 0U, false);
}

static void _weather_root_title(weather_root_state_t *state)
{
    const weather_service_snapshot_t *snapshot = state->snapshot;
    char place[APPS_WEATHER_PLACE_BYTES] = "天气";
    if (snapshot != NULL && snapshot->location.available)
    {
        apps_weather_location_format(place, sizeof(place), &snapshot->location, state->previous_location);
    }
    lv_obj_update_layout(state->page.header);
    const lv_font_t *title_font = app_ui_font(APP_THEME_FONT_HEAD);
    lv_point_t size;
    lv_text_get_size(&size, place, title_font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int32_t width = lv_obj_get_content_width(state->page.title);
    if (width > 0 && size.x > width)
    {
        title_font = app_ui_font(APP_THEME_FONT_BODY);
    }
    lv_obj_set_style_text_font(state->page.title, title_font, 0);
    app_ui_label_set_text_if(state->page.title, place);
}

static void _weather_root_render(weather_root_state_t *state)
{
    const uint32_t changes = weather_ui_sync_snapshot(&state->snapshot, &state->previous_location);
    const weather_service_snapshot_t *snapshot = state->snapshot;
    if (changes & WEATHER_SERVICE_DATA_LOCATION)
    {
        _weather_root_title(state);
    }
    const weather_service_current_t *current = snapshot != NULL && snapshot->current.meta.available ?
        &snapshot->current : NULL;
    if (state->previous_location)
    {
        snapshot = NULL;
    }
    const weather_service_daily_t *daily = snapshot != NULL && snapshot->daily.meta.available &&
                                           snapshot->daily.count ? &snapshot->daily : NULL;
    _weather_root_previews(state, changes, state->retry_cache);
    state->retry_cache = false;
    _weather_root_status(state, current);
    if (changes & (WEATHER_SERVICE_DATA_CURRENT | WEATHER_SERVICE_DATA_DAILY))
    {
        _weather_root_current(state, current, daily);
    }
    if (!(changes & WEATHER_SERVICE_DATA_DAILY))
    {
        return;
    }
    lv_obj_set_hidden(state->daily, daily == NULL);
    if (daily != NULL)
    {
        int32_t low, high;
        weather_ui_week_range(daily, &low, &high);
        char text[48];
        snprintf(text, sizeof(text), "%.0f° ~ %.0f°", low / 10.0,
                 high / 10.0);
        app_ui_set_status_text(state->week, text, APP_UI_STATUS_NEUTRAL);
    }
}

static void _weather_root_request_refresh(void *data)
{
    weather_root_state_t *state = data;
    esp_err_t result = weather_service_request_refresh();
    if (result == ESP_OK)
    {
        state->retry_cache = true;
        _weather_root_set_status(state, "已请求更新", APP_UI_STATUS_ACCENT);
        return;
    }
    app_ui_pull_refresh_set_refreshing(&state->pull, false);
    weather_service_status_snapshot_t status = {0};
    bool known = weather_service_get_status(&status) == ESP_OK;
    if (result == ESP_ERR_TIMEOUT)
    {
        char text[48] = "请稍后刷新";
        if (known && status.retry_after_seconds > 0U)
        {
            snprintf(text, sizeof(text), "%u 秒后可刷新", (unsigned)status.retry_after_seconds);
        }
        _weather_root_set_status(state, text, APP_UI_STATUS_WARNING);
        return;
    }
    const char *reason = known ? weather_ui_state_short_text(status.state) : "";
    _weather_root_set_status(state, reason[0] ? reason : "刷新请求失败", APP_UI_STATUS_ERROR);
}

static void _weather_root_refresh_event(lv_event_t *event)
{
    _weather_root_request_refresh(lv_event_get_user_data(event));
}

static void _weather_root_event(event_bus_msg_id_t msg_id, uint32_t sub_type,
                                const void *payload, size_t payload_size, void *user_data)
{
    weather_root_state_t *state = user_data;
    if (state->page.root != NULL && weather_ui_is_snapshot_event(msg_id, sub_type, payload, payload_size))
    {
        _weather_root_render(state);
    }
}

static void _weather_root_resize(lv_event_t *event)
{
    weather_root_state_t *state = lv_event_get_user_data(event);
    const int32_t width = lv_obj_get_width(state->page.root) - 2 * APP_UI_PAGE_MARGIN;
    if (width > 0)
    {
        lv_obj_set_width(state->page.content, width);
    }
}

static void _weather_root_mount(const app_manager_page_context_t *context)
{
    weather_root_state_t *state = context->state;
    app_ui_page_create(&state->page, "天气", true);
    app_ui_page_set_subtitle(&state->page, "");
    lv_obj_t *parent = state->page.content;
    lv_obj_set_flex_align(state->page.root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(parent, 0, 0);
    lv_obj_set_ext_click_area(parent, APP_UI_PAGE_MARGIN);
    lv_obj_add_event_cb(state->page.root, _weather_root_resize, LV_EVENT_SIZE_CHANGED, state);
    lv_obj_set_parent(state->page.header, parent);
    lv_obj_set_style_bg_opa(state->page.header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(state->page.header, 0, 0);
    lv_obj_set_style_pad_top(state->page.header, APP_UI_PAGE_MARGIN, 0);
    lv_label_set_long_mode(state->page.title, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(state->page.subtitle, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(state->page.subtitle, LV_PCT(100), 0);
    lv_obj_set_style_bg_opa(state->page.subtitle, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(state->page.subtitle, 0, 0);
    app_ui_page_set_action(&state->page, APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH,
                           _weather_root_refresh_event, state);
    lv_obj_set_style_pad_row(parent, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_top(parent, 0, 0);
    _weather_root_create_summary(state, parent);
    state->empty = weather_ui_caption(parent, "", WEATHER_COLOR_MUTED);
    lv_obj_set_width(state->empty, LV_PCT(100));
    lv_obj_set_style_text_align(state->empty, LV_TEXT_ALIGN_CENTER, 0);
    state->wifi = app_ui_add_action_image(parent, APP_IMAGE_UI_WIFI, LV_SYMBOL_WIFI,
                                          "Wi-Fi 设置", NULL, _weather_root_wifi, NULL);
    _weather_root_create_outlook(state, parent);
    app_ui_pull_refresh_attach(&state->pull, &state->page, _weather_root_request_refresh, state);
    if (state->pull.hint != NULL)
    {
        lv_obj_set_style_bg_opa(state->pull.hint, LV_OPA_TRANSP, 0);
    }
    if (state->pull.hint_label != NULL)
    {
        lv_obj_set_style_text_color(state->pull.hint_label, lv_color_hex(WEATHER_COLOR_TEXT), 0);
    }
    weather_background_create(&state->background, state->page.root);
    if (state->background.root != NULL)
    {
        lv_obj_move_to_index(state->background.root, 0);
    }
    lv_obj_set_style_bg_opa(state->page.root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(state->page.content, LV_OPA_TRANSP, 0);
    state->sky_valid = false;
    state->preview_timer = app_ui_timer_create_passive(_weather_root_preview_tick, 1000U, state);
}

static void _weather_root_resume(const app_manager_page_context_t *context)
{
    weather_root_state_t *state = context->state;
    app_ui_pull_refresh_resume(&state->pull);
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        esp_err_t result = event_bus_subscribe(WEATHER_SERVICE_MSG,
                                               WEATHER_SERVICE_MSG_SUB_TYPE_SNAPSHOT,
                                               _weather_root_event, state, EVENT_BUS_DISPATCH_UI,
                                               &state->subscription);
        if (result != ESP_OK)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
            LOG_W("weather subscription failed: %s", esp_err_to_name(result));
        }
    }
    state->retry_cache = true;
    _weather_root_render(state);
    if (state->preview_timer != NULL)
    {
        lv_timer_resume(state->preview_timer);
    }
}

static esp_err_t _weather_root_pause(const app_manager_page_context_t *context)
{
    weather_root_state_t *state = context->state;
    if (state->preview_timer != NULL)
    {
        lv_timer_pause(state->preview_timer);
    }
    esp_err_t result = weather_ui_unsubscribe(&state->subscription);
    app_ui_pull_refresh_pause(&state->pull);
    weather_ui_release_snapshot(&state->snapshot);
    return result;
}

static void _weather_root_unmount(const app_manager_page_context_t *context)
{
    weather_root_state_t *state = context->state;
    if (state->preview_timer != NULL)
    {
        lv_timer_delete(state->preview_timer);
        state->preview_timer = NULL;
    }
    app_ui_pull_refresh_detach(&state->pull);
    weather_ui_release_snapshot(&state->snapshot);
    weather_background_destroy(&state->background);
    app_ui_page_destroy(&state->page);
    *state = (weather_root_state_t)
    {
        .subscription = state->subscription
    };
}

static const app_manager_page_ops_t s_weather_root_ops =
{
    .mount = _weather_root_mount,
    .resume = _weather_root_resume,
    .pause = _weather_root_pause,
    .unmount = _weather_root_unmount,
};

const app_manager_page_definition_t weather_root_page_definition =
{
    .ops = &s_weather_root_ops,
    .memory_size = sizeof(weather_root_state_t),
};
