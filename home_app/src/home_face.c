#define DBG_TAG "home_face"
#include "mt_log.h"

#include "home_face.h"
#include "home_shortcuts_page.h"
#include "app_image_ids.h"
#include "app_ui_theme.h"
#include "app_weather_ui.h"

#define HOME_DIAL_FULL 216
/* Font steps for the centred dial: 64 px at 216+, 56 px down to 180, and
 * 36 px down to 144. Below 144 even the 36 px line cannot clear the ticks, so
 * the seconds dial moves beside the time. */
#define HOME_DIAL_HUGE 180
#define HOME_DIAL_MIN 144
#define HOME_SECONDS_DIAL 92
#define HOME_PAGE_COUNT 2U
#define HOME_PAGE_DOT 6
#define HOME_PAGE_DOT_INSET 6

static lv_obj_t *_home_label(lv_obj_t *parent, const char *text,
                             app_theme_font_id_t role, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    app_ui_make_passive(label, false);
    lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, app_ui_font(role), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *_home_summary(lv_obj_t *parent, uint32_t color)
{
    lv_obj_t *label = _home_label(parent, "", APP_THEME_FONT_SMALL, color);
    lv_obj_set_size(label, LV_PCT(100), lv_font_get_line_height(app_ui_font(APP_THEME_FONT_SMALL)));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    return label;
}

static void _home_launch(lv_event_t *event)
{
    app_ui_request_run(lv_event_get_user_data(event));
}

static void _home_gesture_cancel(lv_event_t *event)
{
    lv_indev_t *indev = lv_event_get_indev(event);
    if (indev != NULL)
    {
        /* A recognized drag must not also become a click on the face. */
        lv_indev_wait_release(indev);
    }
}

static void _home_swipe_next(lv_event_t *event)
{
    _home_gesture_cancel(event);
    app_ui_request_open_page(APP_MANAGER_ID_HOME, HOME_QUICK_PAGE_ID);
}

static void _home_weather(lv_event_t *event)
{
    app_ui_request_open_page(APP_MANAGER_ID_WEATHER, lv_event_get_user_data(event));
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
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, route);
    return button;
}

static lv_obj_t *_home_optional_entry(lv_obj_t *parent, const char *app_id)
{
    if (app_manager_builtin_has_app(app_id))
    {
        return _home_button(parent, _home_launch, (void *)app_id);
    }
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    app_ui_make_passive(box, false);
    return box;
}

static void _home_status(home_face_t *face, lv_obj_t *root)
{
    lv_obj_t *row = app_ui_button_row_create(root, APP_UI_CHIP_HEIGHT);
    lv_obj_set_gesture_bubble(row, true);
    lv_obj_set_style_pad_hor(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_column(row, 4, 0);
    lv_obj_t *date = _home_optional_entry(row, APP_MANAGER_ID_CALENDAR);
    lv_obj_set_gesture_bubble(date, true);
    lv_obj_set_size(date, LV_SIZE_CONTENT, LV_PCT(100));
    lv_obj_set_flex_flow(date, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(date, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    face->date = _home_label(date, "", APP_THEME_FONT_BODY, APP_UI_COLOR_TEXT);
    lv_obj_t *power = app_ui_button_row_create(row, LV_SIZE_CONTENT);
    lv_obj_set_width(power, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(power, 4, 0);
    face->battery = _home_label(power, "--", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    face->charge = app_ui_image(power, 0, LV_SYMBOL_CHARGE, 28);
    app_ui_icon_set_color(face->charge, APP_UI_COLOR_RAIN);
}

static void _home_fit_dial(lv_event_t *event)
{
    home_face_t *face = lv_event_get_user_data(event);
    lv_obj_t *stage = lv_event_get_target_obj(event);
    const int32_t width = lv_obj_get_width(stage);
    const int32_t height = lv_obj_get_height(stage);
    const bool side = height < HOME_DIAL_MIN;
    const int32_t diameter = side ? HOME_SECONDS_DIAL : (width < height ? width : height);
    const app_theme_font_id_t role = side || diameter >= HOME_DIAL_FULL ?
                                     APP_THEME_FONT_TITLE :
                                     (diameter >= HOME_DIAL_HUGE ? APP_THEME_FONT_HUGE :
                                      APP_THEME_FONT_BIGL);
    lv_obj_set_size(face->ring, diameter, diameter);
    lv_obj_align(face->ring, side ? LV_ALIGN_RIGHT_MID : LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_text_font(face->time, app_ui_font(role), 0);
    const int32_t offset = lv_font_get_line_height(app_ui_font(role)) / 2 + APP_UI_GAP;
    const int32_t quality_height = lv_font_get_line_height(app_ui_font(APP_THEME_FONT_SMALL));
    const int32_t overflow = offset + (quality_height + 1) / 2 - height / 2;
    const int32_t lift = side && overflow > 0 ? overflow : 0;
    lv_obj_align(face->time, LV_ALIGN_CENTER, side ? -diameter / 2 : 0, -4 - lift);
    lv_obj_align(face->quality, LV_ALIGN_CENTER, side ? -diameter / 2 : 0, side ? offset - lift : -offset);
    lv_obj_align(face->seconds, LV_ALIGN_CENTER, 0,
                 side ? 0 : offset);
}

static void _home_dial(home_face_t *face, lv_obj_t *root)
{
    lv_obj_t *stage = _home_optional_entry(root, APP_MANAGER_ID_CLOCK);
    lv_obj_set_gesture_bubble(stage, true);
    lv_obj_set_size(stage, LV_PCT(100), 0);
    lv_obj_set_flex_grow(stage, 1);
    face->ring = app_ui_ring_create(stage, HOME_DIAL_FULL, 5, APP_UI_COLOR_TRACK);
    face->ring_angle = -1;
    lv_obj_set_style_arc_color(face->ring, lv_color_hex(APP_UI_COLOR_SUN), LV_PART_INDICATOR);
    lv_obj_set_style_pad_all(face->ring, 0, 0);
    lv_obj_t *ticks = lv_scale_create(face->ring);
    lv_obj_remove_style_all(ticks);
    app_ui_make_passive(ticks, false);
    lv_obj_set_size(ticks, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_all(ticks, APP_UI_GAP, 0);
    lv_scale_set_mode(ticks, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_angle_range(ticks, 354);
    lv_scale_set_rotation(ticks, 270);
    lv_scale_set_total_tick_count(ticks, 60);
    lv_scale_set_major_tick_every(ticks, 5);
    lv_scale_set_label_show(ticks, false);
    lv_obj_set_style_arc_opa(ticks, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_length(ticks, 4, LV_PART_ITEMS);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(ticks, lv_color_hex(APP_UI_COLOR_TRACK), LV_PART_ITEMS);
    lv_obj_set_style_length(ticks, 8, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(ticks, lv_color_hex(APP_UI_COLOR_MUTED), LV_PART_INDICATOR);
    face->seconds = _home_label(face->ring, "--", APP_THEME_FONT_HEAD, APP_UI_COLOR_SUN);
    face->time = _home_label(stage, "--:--", APP_THEME_FONT_TITLE, APP_UI_COLOR_TEXT);
    lv_obj_add_event_cb(stage, _home_fit_dial, LV_EVENT_SIZE_CHANGED, face);
    face->quality = _home_label(stage, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_SUN);
    lv_obj_set_hidden(face->quality, true);
}

static void _home_conditions(home_face_t *face, lv_obj_t *root)
{
    lv_obj_t *row = app_ui_button_row_create(root, LV_SIZE_CONTENT);
    lv_obj_set_gesture_bubble(row, true);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    face->weather = _home_button(row, _home_weather, "root");
    lv_obj_set_gesture_bubble(face->weather, true);
    lv_obj_set_width(face->weather, 0);
    lv_obj_set_flex_grow(face->weather, 1);
    lv_obj_set_style_min_height(face->weather, APP_UI_CHIP_HEIGHT, 0);
    lv_obj_set_style_pad_hor(face->weather, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(face->weather, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(face->weather, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *reading = app_ui_button_row_create(face->weather, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(reading, APP_UI_GAP_TIGHT, 0);
    face->image = lv_image_create(reading);
    lv_obj_set_size(face->image, 40, 40);
    app_ui_make_passive(face->image, false);
    face->temperature = _home_label(reading, "", APP_THEME_FONT_HEAD, APP_UI_COLOR_TEXT);
    face->condition = _home_summary(reading, APP_UI_COLOR_TEXT);
    lv_obj_set_width(face->condition, 0);
    lv_obj_set_flex_grow(face->condition, 1);
    face->weather_arrow = app_ui_image(reading, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 28);
    app_ui_icon_set_color(face->weather_arrow, APP_UI_COLOR_FAINT);
    face->city = _home_summary(face->weather, APP_UI_COLOR_MUTED);
    face->stamp = _home_label(face->weather, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    face->forecast = _home_button(row, _home_open_hourly, NULL);
    lv_obj_set_gesture_bubble(face->forecast, true);
    lv_obj_set_size(face->forecast, LV_SIZE_CONTENT, APP_UI_ROW_HEIGHT);
    lv_obj_set_flex_flow(face->forecast, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(face->forecast, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    app_ui_icon_set_color(app_ui_image(face->forecast, APP_IMAGE_UI_CLOCK, LV_SYMBOL_RIGHT, 28),
                          APP_UI_COLOR_RAIN);
    _home_label(face->forecast, "逐小时", APP_THEME_FONT_SMALL, APP_UI_COLOR_RAIN);
    lv_obj_set_hidden(face->forecast, true);

    face->alert = _home_button(root, _home_weather, "alerts");
    lv_obj_set_gesture_bubble(face->alert, true);
    lv_obj_set_height(face->alert, APP_UI_CHIP_HEIGHT);
    lv_obj_set_style_bg_color(face->alert, lv_color_hex(APP_UI_COLOR_SUN_TINT), 0);
    lv_obj_set_style_bg_opa(face->alert, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(face->alert, APP_UI_GAP, 0);
    lv_obj_set_style_pad_column(face->alert, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(face->alert, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(face->alert, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_icon_set_color(app_ui_image(face->alert, 0, LV_SYMBOL_WARNING, 24), APP_UI_COLOR_SUN);
    face->alert_title = _home_summary(face->alert, APP_UI_COLOR_SUN);
    lv_obj_set_width(face->alert_title, 0);
    lv_obj_set_flex_grow(face->alert_title, 1);
    lv_obj_set_hidden(face->alert, true);
}

void home_page_indicator_create(lv_obj_t *root, uint8_t active_index,
                                int32_t parent_pad_bottom)
{
    if (root == NULL)
    {
        return;
    }
    lv_obj_t *dots = lv_obj_create(root);
    if (dots == NULL)
    {
        return;
    }
    lv_obj_remove_style_all(dots);
    app_ui_make_passive(dots, false);
    lv_obj_set_ignore_layout(dots, true);
    lv_obj_set_size(dots, LV_SIZE_CONTENT, HOME_PAGE_DOT);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, APP_UI_GAP_TIGHT, 0);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0,
                 parent_pad_bottom - HOME_PAGE_DOT_INSET);
    for (uint8_t index = 0U; index < HOME_PAGE_COUNT; ++index)
    {
        lv_obj_t *dot = lv_obj_create(dots);
        lv_obj_remove_style_all(dot);
        app_ui_make_passive(dot, false);
        lv_obj_set_size(dot, HOME_PAGE_DOT, HOME_PAGE_DOT);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(index == active_index ?
                APP_UI_COLOR_TEXT : APP_UI_COLOR_FAINT), 0);
    }
}

void home_face_create(home_face_t *face)
{
    app_ui_page_create_home(&face->page);
    lv_obj_t *root = face->page.content;
    lv_obj_set_scroll_dir(root, LV_DIR_NONE);
    lv_obj_set_style_pad_top(root, APP_MANAGER_CONTROL_CENTER_BAND_HEIGHT, 0);
    lv_obj_set_style_pad_row(root, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(root, true);
    lv_obj_add_event_cb(root, _home_gesture_cancel, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(root, _home_swipe_next, LV_EVENT_GESTURE_LEFT, NULL);
    _home_status(face, root);
    _home_dial(face, root);
    if (app_manager_builtin_has_app(APP_MANAGER_ID_WEATHER))
    {
        _home_conditions(face, root);
    }
    home_page_indicator_create(face->page.root, 0U, APP_UI_PAGE_MARGIN);
}
