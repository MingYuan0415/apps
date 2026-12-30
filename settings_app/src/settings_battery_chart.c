#include "settings_battery_chart.h"

#include <stdlib.h>

lv_obj_t *settings_battery_label(lv_obj_t *parent, const char *text, app_theme_font_id_t role, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, app_ui_font(role), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    app_ui_make_passive(label, false);
    return label;
}

lv_obj_t *settings_battery_card(lv_obj_t *parent, int height, lv_event_cb_t click, void *data)
{
    lv_obj_t *card = app_ui_button_target_create(parent, LV_PCT(100), height, click, data);
    lv_obj_set_clickable(card, click != NULL);
    lv_obj_set_style_radius(card, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_style_pad_hor(card, APP_UI_CARD_PAD, 0);
    return card;
}

static void _chart_rect(lv_layer_t *layer, int x, int y, int w, int h, uint32_t color, int radius)
{
    if (w <= 0 || h <= 0)
    {
        return;
    }
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_color_hex(color);
    rect.radius = radius;
    const lv_area_t area = {.x1 = x, .y1 = y, .x2 = x + w - 1, .y2 = y + h - 1};
    lv_draw_rect(layer, &rect, &area);
}

static int _chart_value(const settings_battery_chart_t *chart, int i)
{
    const battery_point_t *p = &chart->report->points[i];
    return !chart->power ? p->level : p->power_mw == BATTERY_NO_POWER ? -1 : (int)p->power_mw;
}

static void _chart_draw_day(const settings_battery_chart_t *chart, lv_layer_t *layer,
                            int x, int y, int width, int height)
{
    int limit = 100;
    if (chart->power)
    {
        for (int i = 0; i < BATTERY_BUCKETS; ++i)
        {
            const int power = _chart_value(chart, i);
            if (power > limit)
            {
                limit = (power + 99) / 100 * 100;
            }
        }
    }
    const int span = BATTERY_BUCKETS - 1;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.width = 3;
    line.round_start = true;
    line.round_end = true;
    int last_x = 0;
    int last_y = 0;
    bool connected = false;
    for (int i = 0; i < BATTERY_BUCKETS; ++i)
    {
        const int value = _chart_value(chart, i);
        if (value < 0)
        {
            connected = false;
            continue;
        }
        const int px = x + i * width / span;
        const int py = y + height - value * height / limit;
        const bool charging = chart->report->points[i].charging;
        const uint32_t color = charging ? APP_UI_COLOR_SUCCESS :
                               chart->power ? APP_UI_COLOR_SUN : APP_UI_COLOR_RAIN;
        if (charging)
        {
            _chart_rect(layer, px - 1, y + height + 5, 3, 3, APP_UI_COLOR_SUCCESS, 0);
        }
        if (connected && (px != last_x || py != last_y))
        {
            line.color = lv_color_hex(color);
            line.p1.x = last_x;
            line.p1.y = last_y;
            line.p2.x = px;
            line.p2.y = py;
            lv_draw_line(layer, &line);
        }
        if (!connected || i == span || i == chart->point)
        {
            const int r = i == chart->point ? 5 : 3;
            _chart_rect(layer, px - r, py - r, 2 * r + 1, 2 * r + 1,
                        i == chart->point ? APP_UI_COLOR_TEXT : color, r);
        }
        last_x = px;
        last_y = py;
        connected = true;
    }
}

static void _chart_draw(lv_event_t *event)
{
    const settings_battery_chart_t *chart = lv_event_get_user_data(event);
    if (!chart->available || !chart->report)
    {
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(chart->plot, &area);
    const int x = area.x1 + 6;
    const int y = area.y1 + 6;
    const int width = lv_area_get_width(&area) - 12;
    const int height = lv_area_get_height(&area) - 16;
    for (int i = 0; i <= 2; ++i)
    {
        _chart_rect(layer, x, y + height * i / 2, width, 1, APP_UI_COLOR_HAIRLINE, 0);
    }
    if (!chart->weekly)
    {
        _chart_draw_day(chart, layer, x, y, width, height);
        return;
    }
    const int step = width / BATTERY_DAYS;
    for (int i = 0; i < BATTERY_DAYS; ++i)
    {
        const battery_day_t *day = &chart->report->days[i];
        const int left = x + (2 * i + 1) * width / (2 * BATTERY_DAYS) - step / 4;
        if (day->samples)
        {
            const int bar = 3 + day->average * (height - 3) / 100;
            _chart_rect(layer, left, y + height - bar, step / 2, bar,
                        i == chart->day ? APP_UI_COLOR_SUN : APP_UI_COLOR_RAIN, 5);
            if (day->charging_ms)
            {
                _chart_rect(layer, left, y + height + 5, step / 2, 3, APP_UI_COLOR_SUCCESS, 0);
            }
        }
        if (chart->day == i && !day->samples)
        {
            _chart_rect(layer, left, y + height - 2, step / 2, 3, APP_UI_COLOR_SUN, 0);
        }
    }
}

void settings_battery_chart_create(settings_battery_chart_t *chart, lv_obj_t *parent, int height, bool preview)
{
    chart->day = BATTERY_TODAY;
    chart->point = -1;
    chart->report = calloc(1, sizeof(*chart->report));
    chart->plot = lv_obj_create(parent);
    lv_obj_remove_style_all(chart->plot);
    app_ui_make_passive(chart->plot, false);
    lv_obj_set_size(chart->plot, LV_PCT(100), height);
    lv_obj_align(chart->plot, LV_ALIGN_BOTTOM_MID, 0, preview ? -7 : -36);
    lv_obj_add_event_cb(chart->plot, _chart_draw, LV_EVENT_DRAW_MAIN, chart);
    chart->hint = settings_battery_label(chart->plot, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    lv_obj_set_style_bg_opa(chart->hint, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(chart->hint, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_pad_hor(chart->hint, 6, 0);
    lv_obj_center(chart->hint);
    if (preview)
    {
        return;
    }
    chart->left = settings_battery_label(parent, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
    chart->middle = settings_battery_label(parent, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
    chart->right = settings_battery_label(parent, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
    lv_obj_align(chart->left, LV_ALIGN_BOTTOM_LEFT, 0, -8);
    lv_obj_align(chart->middle, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_align(chart->right, LV_ALIGN_BOTTOM_RIGHT, 0, -8);
}

bool settings_battery_chart_refresh(settings_battery_chart_t *chart)
{
    const bool valid = chart->report && (chart->previous ?
                                         battery_service_previous_usage(chart->day, chart->report) :
                                         battery_service_usage(chart->day, chart->report)) == ESP_OK;
    chart->available = valid;
    int count = 0;
    if (valid)
    {
        const int length = chart->weekly ? BATTERY_DAYS : BATTERY_BUCKETS;
        for (int i = 0; i < length; ++i)
        {
            count += chart->weekly ? chart->report->days[i].samples > 0 : _chart_value(chart, i) >= 0;
        }
    }
    lv_obj_set_hidden(chart->hint, count >= 2);
    app_ui_label_set_text_if(chart->hint, !valid ? "记录不可用" : count ? "正在积累数据" : "暂无数据");
    if (chart->left)
    {
        app_ui_label_set_text_if(chart->left, chart->weekly ? "6 天前" : "24 h 前");
        app_ui_label_set_text_if(chart->middle, chart->weekly ? "3 天前" : "12 h 前");
        app_ui_label_set_text_if(chart->right, chart->previous ? "保存时" :
                                 chart->weekly && valid && chart->report->dated ? "今天" : "现在");
    }
    lv_obj_invalidate(chart->plot);
    return valid;
}

void settings_battery_chart_release(settings_battery_chart_t *chart)
{
    free(chart->report);
    chart->report = NULL;
}
