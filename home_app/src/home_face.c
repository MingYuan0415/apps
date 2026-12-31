#define DBG_TAG "home_face"
#include "mt_log.h"

#include "home_face.h"
#include "home_shortcuts_page.h"
#include "home_styles_page.h"
#include "app_image_ids.h"
#include "app_ui_theme.h"
#include "app_weather_ui.h"

#define HOME_COLOR_INK        0xF2FBFFU
#define HOME_COLOR_SOFT       0xACC8DCU
#define HOME_COLOR_FORECAST   0x93E8FFU
#define HOME_COLOR_DAWN       0x04141DU
#define HOME_COLOR_DUSK       0x0B0D21U

#define HOME_HORIZON_FALLBACK 52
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

static void _home_choose_style(lv_event_t *event)
{
    _home_gesture_cancel(event);
    app_manager_haptics_play(APP_MANAGER_HAPTIC_CONFIRM);
    app_ui_request_open_page(APP_MANAGER_ID_HOME, HOME_STYLES_PAGE_ID);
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
    lv_obj_t *button = app_ui_button_target_create(parent, LV_PCT(100), LV_SIZE_CONTENT, callback, route);
    lv_obj_add_event_cb(button, _home_choose_style, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x213953), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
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

static void _home_battery_open(lv_event_t *event)
{
    lv_event_stop_bubbling(event);
    app_ui_request_open_page(APP_MANAGER_ID_SETTINGS, APP_MANAGER_ID_SETTINGS_BATTERY);
}

static lv_obj_t *_home_battery_container(lv_obj_t *parent)
{
    lv_obj_t *power = app_ui_button_row_create(parent, LV_SIZE_CONTENT);
    lv_obj_set_width(power, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(power, 4, 0);
    lv_obj_set_clickable(power, true);
    lv_obj_set_gesture_bubble(power, true);
    lv_obj_set_ext_click_area(power, 10);
    lv_obj_set_event_bubble(power, false);
    lv_obj_add_event_cb(power, _home_choose_style, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(power, _home_battery_open, LV_EVENT_SHORT_CLICKED, NULL);
    return power;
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
    face->date = _home_label(date, "", APP_THEME_FONT_BODY, HOME_COLOR_INK);
    lv_obj_t *power = _home_battery_container(row);
    face->battery = _home_label(power, "--", APP_THEME_FONT_SMALL, HOME_COLOR_SOFT);
    face->charge = app_ui_image(power, 0, LV_SYMBOL_CHARGE, 28);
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
    lv_obj_set_size(face->dial.ring, diameter, diameter);
    lv_obj_align(face->dial.ring, side ? LV_ALIGN_RIGHT_MID : LV_ALIGN_CENTER, 0, 0);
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
    face->dial.ring = app_ui_ring_create(stage, HOME_DIAL_FULL, 7, 0x304666);
    face->ring_angle = -1;
    lv_obj_set_style_radius(face->dial.ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(face->dial.ring, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(face->dial.ring, 0, 0);
    lv_obj_t *ticks = app_ui_round_ticks_create(face->dial.ring, 60, 5);
    face->dial.ticks = ticks;
    lv_obj_set_style_pad_all(ticks, 11, 0);
    lv_obj_set_style_length(ticks, 4, LV_PART_ITEMS);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(ticks, lv_color_hex(0x6685A1), LV_PART_ITEMS);
    lv_obj_set_style_length(ticks, 8, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(ticks, 3, LV_PART_INDICATOR);
    face->seconds = _home_label(face->dial.ring, "--", APP_THEME_FONT_HEAD, HOME_COLOR_INK);
    face->time = _home_label(stage, "--:--", APP_THEME_FONT_TITLE, HOME_COLOR_INK);
    lv_obj_add_event_cb(stage, _home_fit_dial, LV_EVENT_SIZE_CHANGED, face);
    face->quality = _home_label(stage, "", APP_THEME_FONT_SMALL, 0xFFDF8B);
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
    lv_obj_set_style_pad_left(face->weather, 4, 0);
    lv_obj_set_flex_flow(face->weather, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(face->weather, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *reading = app_ui_button_row_create(face->weather, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(reading, APP_UI_GAP_TIGHT, 0);
    face->image = lv_image_create(reading);
    lv_obj_set_size(face->image, 40, 40);
    app_ui_make_passive(face->image, false);
    app_ui_icon_set_color(face->image, HOME_COLOR_FORECAST);
    face->temperature = _home_label(reading, "", APP_THEME_FONT_HEAD, HOME_COLOR_INK);
    face->condition = _home_summary(reading, HOME_COLOR_INK);
    lv_obj_set_width(face->condition, 0);
    lv_obj_set_flex_grow(face->condition, 1);
    face->weather_arrow = app_ui_image(reading, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 28);
    app_ui_icon_set_color(face->weather_arrow, HOME_COLOR_SOFT);
    face->city = _home_summary(face->weather, HOME_COLOR_SOFT);
    face->stamp = _home_label(face->weather, "", APP_THEME_FONT_SMALL, HOME_COLOR_SOFT);
    face->forecast = _home_button(row, _home_open_hourly, NULL);
    lv_obj_set_gesture_bubble(face->forecast, true);
    lv_obj_set_size(face->forecast, LV_SIZE_CONTENT, APP_UI_ROW_HEIGHT);
    lv_obj_set_style_bg_color(face->forecast, lv_color_hex(0x132D46), 0);
    lv_obj_set_style_bg_opa(face->forecast, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(face->forecast, 14, 0);
    lv_obj_set_flex_flow(face->forecast, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(face->forecast, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    app_ui_icon_set_color(app_ui_image(face->forecast, APP_IMAGE_UI_CLOCK, LV_SYMBOL_RIGHT, 28),
                          HOME_COLOR_FORECAST);
    _home_label(face->forecast, "逐小时", APP_THEME_FONT_SMALL, HOME_COLOR_FORECAST);
    lv_obj_set_hidden(face->forecast, true);

    face->alert = _home_button(root, _home_weather, "alerts");
    lv_obj_set_gesture_bubble(face->alert, true);
    lv_obj_set_height(face->alert, APP_UI_CHIP_HEIGHT);
    lv_obj_set_style_bg_color(face->alert, lv_color_hex(0x482437), 0);
    lv_obj_set_style_bg_opa(face->alert, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(face->alert, APP_UI_GAP, 0);
    lv_obj_set_style_pad_column(face->alert, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(face->alert, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(face->alert, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_icon_set_color(app_ui_image(face->alert, 0, LV_SYMBOL_WARNING, 24), 0xFFCF84);
    face->alert_title = _home_summary(face->alert, 0xFFDFAC);
    lv_obj_set_width(face->alert_title, 0);
    lv_obj_set_flex_grow(face->alert_title, 1);
    lv_obj_set_hidden(face->alert, true);
}

void home_page_indicator_create(lv_obj_t *root, uint8_t active_index)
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
                 lv_obj_get_style_pad_bottom(root, LV_PART_MAIN) - HOME_PAGE_DOT_INSET);
    for (uint8_t index = 0U; index < HOME_PAGE_COUNT; ++index)
    {
        lv_obj_t *dot = lv_obj_create(dots);
        lv_obj_remove_style_all(dot);
        app_ui_make_passive(dot, false);
        lv_obj_set_size(dot, HOME_PAGE_DOT, HOME_PAGE_DOT);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(index == active_index ?
                HOME_COLOR_INK : 0x57738A), 0);
    }
}

bool home_dial_set_hour(home_dial_t *dial, int hour)
{
    const bool day = hour >= 6 && hour < 18;
    const uint32_t scene = dial->preview ?
                           (day ? APP_IMAGE_HOME_DAY_CARD : APP_IMAGE_HOME_NIGHT_CARD) :
                           (day ? APP_IMAGE_HOME_DAY : APP_IMAGE_HOME_NIGHT);
    if (dial->scene_id == scene)
    {
        return false;
    }
    dial->scene_id = scene;
    const lv_image_dsc_t *artwork = NULL;
    if (app_manager_get_image(scene, &artwork) == ESP_OK && artwork != NULL)
    {
        lv_image_set_src(dial->horizon, artwork);
        if (!dial->preview)
        {
            const int32_t height = artwork->header.h;
            lv_obj_set_style_pad_top(lv_obj_get_parent(dial->horizon), height, 0);
            lv_obj_align(dial->horizon, LV_ALIGN_TOP_MID, 0, -height);
        }
    }
    lv_obj_set_hidden(dial->horizon, artwork == NULL);
    dial->accent = lv_color_hex(day ? 0x61F4CE : 0xBEA4FF);
    lv_obj_set_style_bg_color(lv_obj_get_parent(dial->horizon),
                              lv_color_hex(day ? HOME_COLOR_DAWN : HOME_COLOR_DUSK), 0);
    lv_obj_set_style_bg_color(dial->ring, lv_color_hex(day ? 0x0B303A : 0x1C2146), 0);
    lv_obj_set_style_arc_color(dial->ring, lv_color_hex(day ? 0x215059 : 0x373B64), LV_PART_MAIN);
    lv_obj_set_style_arc_color(dial->ring, dial->accent, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(dial->ticks, dial->accent, LV_PART_INDICATOR);
    return true;
}

void home_face_set_hour(home_face_t *face, int hour)
{
    if (home_dial_set_hour(&face->dial, hour))
    {
        lv_obj_set_style_text_color(face->seconds, face->dial.accent, 0);
        lv_obj_set_style_text_color(face->charge, face->dial.accent, 0);
    }
}

static void _home_scene_tap(lv_event_t *event)
{
    home_face_t *face = lv_event_get_user_data(event);
    if (face->tank.backdrop != NULL)
    {
        lv_point_t point;
        lv_indev_get_point(lv_event_get_indev(event), &point);
        home_aquarium_feed(&face->tank, point);
    }
    else if (face->readouts != NULL)
    {
        const bool hide = !lv_obj_is_hidden(face->readouts);
        face->hidden_at = lv_tick_get();
        lv_obj_set_hidden(face->readouts, hide);
        lv_obj_set_hidden(face->photo.shade, hide);
    }
}

static void _home_scene(home_face_t *face, home_style_t style)
{
    lv_obj_t *root = face->root;
    const bool tank = style == HOME_STYLE_AQUARIUM;
    const uint32_t ink = tank ? 0xB2ECD9 : 0xFFE8CF;
    lv_obj_t *overlay = root;
    if (tank)
    {
        if (!home_aquarium_create(&face->tank, root, false))
        {
            face->time = _home_label(root, "--:--", APP_THEME_FONT_TITLE, HOME_COLOR_INK);
            lv_obj_align(face->time, LV_ALIGN_TOP_MID, 0, 28);
        }
    }
    else
    {
        home_photo_create(&face->photo, root, false);
        overlay = lv_obj_create(root);
        face->readouts = overlay;
        lv_obj_remove_style_all(overlay);
        app_ui_make_passive(overlay, false);
        lv_obj_set_gesture_bubble(overlay, true);
        lv_obj_set_size(overlay, LV_PCT(100), LV_PCT(100));
        face->time = _home_label(overlay, "--:--", APP_THEME_FONT_TITLE, 0xFFF7DF);
        lv_obj_align(face->time, LV_ALIGN_TOP_LEFT,
                     app_ui_safe_edge(APP_UI_SAFE_LEFT, 22),
                     app_ui_safe_edge(APP_UI_SAFE_TOP, 16));
    }

    lv_obj_t *row = app_ui_button_row_create(overlay, LV_SIZE_CONTENT);
    lv_obj_set_width(row, LV_SIZE_CONTENT);
    lv_obj_set_gesture_bubble(row, true);
    lv_obj_set_style_pad_column(row, 6, 0);
    face->date = _home_label(tank ? row : overlay, "", tank ? APP_THEME_FONT_SMALL :
                             APP_THEME_FONT_BODY, ink);
    if (tank)
    {
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 118);
    }
    else
    {
        lv_obj_align(face->date, LV_ALIGN_TOP_LEFT,
                     app_ui_safe_edge(APP_UI_SAFE_LEFT, 25),
                     app_ui_safe_edge(APP_UI_SAFE_TOP, 94));
        lv_obj_align(row, LV_ALIGN_TOP_RIGHT,
                     -app_ui_safe_edge(APP_UI_SAFE_RIGHT, 22),
                     app_ui_safe_edge(APP_UI_SAFE_TOP, 27));
    }
    lv_obj_t *power = _home_battery_container(row);
    face->battery = _home_label(power, "--", APP_THEME_FONT_SMALL, ink);
    face->charge = app_ui_image(power, 0, LV_SYMBOL_CHARGE, 28);
    app_ui_icon_set_color(face->charge, ink);
    face->quality = _home_label(overlay, "", APP_THEME_FONT_SMALL, 0xFFDF8B);
    lv_obj_align(face->quality, tank ? LV_ALIGN_TOP_MID : LV_ALIGN_TOP_RIGHT,
                 tank ? 0 : -app_ui_safe_edge(APP_UI_SAFE_RIGHT, 22),
                 tank ? app_ui_safe_edge(APP_UI_SAFE_TOP, 14) :
                 app_ui_safe_edge(APP_UI_SAFE_TOP, 94));
    lv_obj_set_hidden(face->quality, true);
    home_page_indicator_create(overlay, 0U);
    lv_obj_add_event_cb(root, _home_scene_tap, LV_EVENT_SHORT_CLICKED, face);
}

void home_face_create(home_face_t *face, lv_obj_t *screen, home_style_t style)
{
    lv_obj_t *root = app_ui_root_create(screen, HOME_COLOR_DUSK);
    if (root == NULL)
    {
        return;
    }
    face->root = root;
    lv_obj_set_clickable(root, true);
    lv_obj_add_event_cb(root, _home_gesture_cancel, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(root, _home_swipe_next, LV_EVENT_GESTURE_LEFT, NULL);
    lv_obj_add_event_cb(root, _home_choose_style, LV_EVENT_LONG_PRESSED, NULL);
    if (style != HOME_STYLE_TODAY)
    {
        _home_scene(face, style);
        return;
    }
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(root, APP_UI_PAGE_MARGIN, 0);
    lv_obj_set_style_pad_top(root, app_ui_safe_edge(APP_UI_SAFE_TOP, HOME_HORIZON_FALLBACK), 0);
    lv_obj_set_style_pad_bottom(root,
                                app_ui_safe_edge(APP_UI_SAFE_BOTTOM, APP_UI_PAGE_MARGIN), 0);
    app_ui_apply_safe_padding(root, true, false, false);
    lv_obj_set_style_pad_row(root, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    /* The passive horizon fills the pull band, leaving the date fully tappable below it. */
    face->dial.horizon = lv_image_create(root);
    app_ui_make_passive(face->dial.horizon, false);
    lv_obj_set_ignore_layout(face->dial.horizon, true);
    _home_status(face, root);
    _home_dial(face, root);
    if (app_manager_builtin_has_app(APP_MANAGER_ID_WEATHER))
    {
        _home_conditions(face, root);
    }
    home_page_indicator_create(root, 0U);
}
