#define DBG_TAG "home_face"
#include "mt_log.h"

#include "home_face.h"
#include "home_shortcuts_page.h"
#include "app_ui_theme.h"
#include "app_weather_ui.h"

#define HOME_DAY_HOURS 24
#define HOME_DAY_MARKER_WIDTH 4

static void _home_flow(lv_obj_t *object, bool row, lv_flex_align_t main)
{
    lv_obj_set_flex_flow(object, row ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(object, main, row ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);
}

static lv_obj_t *_home_box(lv_obj_t *parent, bool row)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_PCT(100), LV_SIZE_CONTENT);
    app_ui_make_passive(box, false);
    _home_flow(box, row, LV_FLEX_ALIGN_START);
    return box;
}

static lv_obj_t *_home_label(lv_obj_t *parent, const char *text,
                             app_theme_font_id_t role, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, app_ui_font(role), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    app_ui_make_passive(label, false);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *_home_summary(lv_obj_t *parent, app_theme_font_id_t role, uint32_t color)
{
    lv_obj_t *label = _home_label(parent, "", role, color);
    lv_obj_set_size(label, LV_PCT(100), lv_font_get_line_height(app_ui_font(role)));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    return label;
}

static void _home_position_day_marker(home_face_t *face)
{
    lv_obj_t *scale = lv_obj_get_parent(face->day_marker);
    const int32_t travel = lv_obj_get_content_width(scale) - HOME_DAY_MARKER_WIDTH;
    if (face->day_minute >= 0 && travel > 0)
    {
        const int32_t minutes = HOME_DAY_HOURS * 60;
        lv_obj_set_x(face->day_marker, (travel * face->day_minute + minutes / 2) / minutes);
    }
}

static void _home_resize_day_scale(lv_event_t *event)
{
    _home_position_day_marker(lv_event_get_user_data(event));
}

void home_face_set_day_minute(home_face_t *face, int minute)
{
    if (minute != face->day_minute)
    {
        face->day_minute = minute;
        lv_obj_set_hidden(face->day_marker, minute < 0);
        _home_position_day_marker(face);
    }
}

static void _home_day_scale(home_face_t *face, lv_obj_t *clock)
{
    lv_obj_t *group = _home_box(clock, false);
    lv_obj_t *scale = lv_scale_create(group);
    lv_obj_remove_style_all(scale);
    app_ui_make_passive(scale, false);
    lv_obj_set_size(scale, LV_PCT(100), 20);
    lv_scale_set_mode(scale, LV_SCALE_MODE_HORIZONTAL_BOTTOM);
    lv_scale_set_total_tick_count(scale, HOME_DAY_HOURS + 1);
    lv_scale_set_major_tick_every(scale, 6);
    lv_scale_set_label_show(scale, false);
    lv_obj_set_style_pad_ver(scale, 4, 0);
    lv_obj_set_style_line_width(scale, 0, LV_PART_MAIN);
    lv_obj_set_style_length(scale, 6, LV_PART_ITEMS);
    lv_obj_set_style_line_width(scale, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(scale, lv_color_hex(APP_UI_COLOR_FAINT), LV_PART_ITEMS);
    lv_obj_set_style_length(scale, 12, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(scale, 2, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(scale, lv_color_hex(APP_UI_COLOR_MUTED), LV_PART_INDICATOR);

    face->day_minute = -1;
    face->day_marker = lv_obj_create(scale);
    lv_obj_remove_style_all(face->day_marker);
    app_ui_make_passive(face->day_marker, false);
    lv_obj_set_size(face->day_marker, HOME_DAY_MARKER_WIDTH, 20);
    lv_obj_align(face->day_marker, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_bg_color(face->day_marker, lv_color_hex(APP_UI_COLOR_SUN), 0);
    lv_obj_set_style_bg_opa(face->day_marker, LV_OPA_COVER, 0);
    lv_obj_set_hidden(face->day_marker, true);
    lv_obj_add_event_cb(scale, _home_resize_day_scale, LV_EVENT_SIZE_CHANGED, face);

    lv_obj_t *labels = _home_box(group, true);
    _home_flow(labels, true, LV_FLEX_ALIGN_SPACE_BETWEEN);
    _home_label(labels, "00", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
    _home_label(labels, "12", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
    _home_label(labels, "24", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
}

static void _home_open(lv_event_t *event)
{
    const char *route = lv_event_get_user_data(event);
    if (route == NULL)
    {
        app_ui_request_open_page(APP_MANAGER_ID_HOME, HOME_QUICK_PAGE_ID);
    }
    else
    {
        app_ui_request_open_page(APP_MANAGER_ID_WEATHER, route);
    }
}

static void _home_open_hourly(lv_event_t *event)
{
    (void)event;
    const app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_WEATHER, .page_id = APP_WEATHER_FORECAST_ROUTE,
        .transition = {.effect = APP_MANAGER_TRANSITION_DEFAULT},
        .has_arguments = true,
        .arguments = {
            .version = APP_MANAGER_TYPED_BLOB_VERSION, .type = APP_WEATHER_OPEN_HOURLY,
            .size = sizeof(uint8_t), .payload = {1U}
        },
    };
    esp_err_t result = app_manager_navigate_async(&request, NULL, NULL);
    if (result != ESP_OK)
    {
        LOG_W("open hourly: %s", esp_err_to_name(result));
    }
}

static lv_obj_t *_home_button(lv_obj_t *parent, lv_event_cb_t callback, void *route)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    app_ui_click_only(button);
    lv_obj_set_size(button, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, route);
    return button;
}

static void _home_conditions(home_face_t *face, lv_obj_t *root)
{
    lv_obj_t *section = _home_box(root, false);
    lv_obj_set_style_pad_row(section, APP_UI_GAP_TIGHT, 0);
    face->weather = _home_button(section, _home_open, "root");
    _home_flow(face->weather, true, LV_FLEX_ALIGN_START);
    lv_obj_set_style_min_height(face->weather, APP_UI_ROW_HEIGHT, 0);
    lv_obj_set_style_pad_column(face->weather, APP_UI_GAP, 0);
    face->image = lv_image_create(face->weather);
    lv_obj_set_size(face->image, 40, 40);
    app_ui_make_passive(face->image, false);
    lv_obj_t *details = _home_box(face->weather, false);
    lv_obj_set_width(details, 0);
    lv_obj_set_flex_grow(details, 1);
    lv_obj_t *reading = _home_box(details, true);
    lv_obj_set_style_pad_column(reading, APP_UI_GAP_TIGHT, 0);
    face->temperature = _home_label(reading, "", APP_THEME_FONT_BIGL, APP_UI_COLOR_TEXT);
    face->condition = _home_summary(reading, APP_THEME_FONT_BODY, APP_UI_COLOR_TEXT);
    lv_obj_set_width(face->condition, 0);
    lv_obj_set_flex_grow(face->condition, 1);
    face->city = _home_summary(details, APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    face->stamp = _home_label(details, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    face->alert = _home_button(section, _home_open, "alerts");
    lv_obj_set_height(face->alert, APP_UI_CHIP_HEIGHT);
    _home_flow(face->alert, true, LV_FLEX_ALIGN_START);
    face->alert_title = _home_summary(face->alert, APP_THEME_FONT_SMALL, APP_UI_COLOR_SUN);
    lv_obj_set_hidden(face->alert, true);
}

void home_face_create(home_face_t *face, bool weather)
{
    app_ui_page_create_home(&face->page);
    lv_obj_t *root = face->page.content;
    lv_obj_set_scroll_dir(root, LV_DIR_NONE);
    lv_obj_set_style_pad_all(root, APP_UI_PAGE_MARGIN + APP_UI_GAP_TIGHT, 0);
    _home_flow(root, false, LV_FLEX_ALIGN_SPACE_BETWEEN);
    lv_obj_t *clock = _home_box(root, false);
    lv_obj_set_style_pad_row(clock, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *top = _home_box(clock, true);
    face->date = _home_label(top, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    lv_obj_set_flex_grow(face->date, 1);
    face->charge = app_ui_image(top, 0U, LV_SYMBOL_CHARGE, 28);
    app_ui_icon_set_color(face->charge, APP_UI_COLOR_RAIN);
    lv_obj_set_hidden(face->charge, true);
    face->battery = _home_label(top, "--", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    face->time = _home_label(clock, "--:--:--", APP_THEME_FONT_HUGE, APP_UI_COLOR_TEXT);
    _home_day_scale(face, clock);
    face->quality = _home_label(clock, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_FAINT);
    if (weather)
    {
        _home_conditions(face, root);
    }
    lv_obj_t *footer = _home_box(root, true);
    lv_obj_set_height(footer, APP_UI_CHIP_HEIGHT);
    lv_obj_set_style_pad_column(footer, APP_UI_GAP_TIGHT, 0);
    if (weather)
    {
        lv_obj_t *leading = _home_box(footer, true);
        lv_obj_set_width(leading, 0);
        lv_obj_set_flex_grow(leading, 1);
        face->forecast = _home_button(leading, _home_open_hourly, NULL);
        lv_obj_set_size(face->forecast, LV_SIZE_CONTENT, APP_UI_CHIP_HEIGHT);
        _home_flow(face->forecast, true, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_column(face->forecast, APP_UI_GAP_TIGHT, 0);
        _home_label(face->forecast, "逐小时预报", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
        app_ui_icon_set_color(app_ui_image(face->forecast, 0, LV_SYMBOL_RIGHT, 16),
                              APP_UI_COLOR_MUTED);
        lv_obj_set_hidden(face->forecast, true);
    }
    lv_obj_t *quick = _home_button(footer, _home_open, NULL);
    lv_obj_set_size(quick, weather ? LV_SIZE_CONTENT : LV_PCT(100), LV_PCT(100));
    _home_flow(quick, true, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(quick, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_column(quick, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_bg_color(quick, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(quick, LV_OPA_COVER, 0);
    app_ui_icon_set_color(app_ui_image(quick, 0, LV_SYMBOL_LIST, 20), APP_UI_COLOR_RAIN);
    _home_label(quick, "常用", APP_THEME_FONT_BODY, APP_UI_COLOR_TEXT);
}
