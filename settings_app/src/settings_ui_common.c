#include "settings_ui_common.h"

#include "app_image_ids.h"

static uint32_t _status_ink(app_ui_status_t status)
{
    switch (status)
    {
    case APP_UI_STATUS_ACCENT:
        return APP_UI_COLOR_RAIN;
    case APP_UI_STATUS_SUCCESS:
        return APP_UI_COLOR_SUCCESS;
    case APP_UI_STATUS_WARNING:
        return APP_UI_COLOR_SUN;
    case APP_UI_STATUS_ERROR:
        return APP_UI_COLOR_WARNING;
    case APP_UI_STATUS_NEUTRAL:
    default:
        return APP_UI_COLOR_MUTED;
    }
}

static void _group_row_base(lv_obj_t *group, lv_obj_t *row, int32_t height,
                            bool grow)
{
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, grow ? LV_SIZE_CONTENT : height);
    if (grow)
    {
        lv_obj_set_style_min_height(row, height, 0);
    }
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(row, 12, 0);
    lv_obj_set_style_pad_right(row, 8, 0);
    lv_obj_set_style_pad_top(row, 8, 0);
    lv_obj_set_style_pad_bottom(row, 8, 0);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_radius(row, APP_UI_RADIUS_CONTROL, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_shadow_width(row, 0, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    if (lv_obj_get_child_count(group) > 1U)
    {
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row,
                                      lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
        lv_obj_set_style_border_opa(row, LV_OPA_COVER, 0);
    }
}

void settings_ui_open_page_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        app_ui_request_open_page(APP_MANAGER_ID_SETTINGS, lv_event_get_user_data(event));
    }
}

lv_obj_t *settings_ui_add_link(lv_obj_t *group, uint32_t image_id,
                               const char *fallback_symbol, const char *title,
                               const char *page_id)
{
    lv_obj_t *row = lv_button_create(group);
    app_ui_click_only(row);
    _group_row_base(group, row, APP_UI_VALUE_ROW_HEIGHT, false);
    lv_obj_set_style_pad_left(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_right(row, 4, 0);
    lv_obj_add_event_cb(row, settings_ui_open_page_event, LV_EVENT_CLICKED, (void *)page_id);
    app_ui_icon_set_color(app_ui_image(row, image_id, fallback_symbol, 24), APP_UI_COLOR_MUTED);

    lv_obj_t *name = lv_label_create(row);
    lv_obj_set_width(name, 0);
    lv_obj_set_flex_grow(name, 1);
    lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(name, title);

    lv_obj_t *value = lv_label_create(row);
    lv_obj_set_style_text_font(value, app_ui_font(APP_THEME_FONT_SMALL), 0);
    app_ui_set_status_text(value, "", APP_UI_STATUS_NEUTRAL);
    app_ui_icon_set_color(app_ui_image(row, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 20),
                          APP_UI_COLOR_FAINT);
    return value;
}

lv_obj_t *settings_ui_add_detail(lv_obj_t *group, const char *title, const char *text)
{
    lv_obj_t *value;
    lv_obj_t *row = app_ui_group_add_value(group, title, "", &value);
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(row, APP_UI_VALUE_ROW_HEIGHT, 0);
    lv_obj_set_style_pad_ver(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_height(value, LV_SIZE_CONTENT);
    lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(value, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_label_set_text(value, text);
    return value;
}

lv_obj_t *settings_ui_add_readout(lv_obj_t *parent, const char *caption,
                                  lv_obj_t **value_out)
{
    if (value_out != NULL)
    {
        *value_out = NULL;
    }
    lv_obj_t *box = lv_obj_create(parent);
    if (box == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(box);
    lv_obj_set_width(box, LV_PCT(100));
    lv_obj_set_height(box, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(box, 0, 0);
    app_ui_make_passive(box, false);

    lv_obj_t *caption_label = lv_label_create(box);
    lv_obj_set_style_text_font(caption_label,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(caption_label,
                                lv_color_hex(APP_UI_COLOR_FAINT), 0);
    lv_label_set_text(caption_label, caption != NULL ? caption : "");

    lv_obj_t *value = lv_label_create(box);
    lv_obj_set_width(value, LV_PCT(100));
    lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(value, app_ui_font(APP_THEME_FONT_HUGE), 0);
    lv_obj_set_style_text_color(value, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(value, "--");
    if (value_out != NULL)
    {
        *value_out = value;
    }
    return box;
}

lv_obj_t *settings_ui_add_level_row(lv_obj_t *parent, const char *title, uint32_t image_id,
                                    const char *fallback_symbol,
                                    uint32_t accent,
                                    int32_t minimum, int32_t maximum,
                                    int32_t value,
                                    lv_event_cb_t callback, void *user_data,
                                    lv_obj_t **slider_out,
                                    lv_obj_t **value_out)
{
    lv_obj_t *box = app_ui_group_create(parent);
    lv_obj_set_style_pad_all(box, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(box, APP_UI_GAP, 0);
    lv_obj_t *row = app_ui_button_row_create(box, LV_SIZE_CONTENT);
    app_ui_icon_set_color(app_ui_image(row, image_id, fallback_symbol, 26), accent);
    lv_obj_t *name = lv_label_create(row);
    lv_obj_set_flex_grow(name, 1);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(name, title);

    *value_out = lv_label_create(row);
    lv_obj_set_style_text_color(*value_out, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(*value_out, app_ui_font(APP_THEME_FONT_HEAD), 0);
    lv_label_set_text(*value_out, "--");

    lv_obj_t *slider = lv_slider_create(box);
    lv_obj_set_size(slider, LV_PCT(100), 32);
    lv_slider_set_range(slider, minimum, maximum);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(slider, lv_color_hex(APP_UI_COLOR_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_all(slider, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(slider, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_pad_all(slider, 0, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(APP_UI_COLOR_TEXT), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 0, LV_PART_KNOB);
    lv_obj_set_style_border_color(slider, lv_color_hex(APP_UI_COLOR_SURFACE), LV_PART_KNOB);
    lv_obj_set_style_border_width(slider, 4, LV_PART_KNOB);
    lv_obj_set_style_shadow_width(slider, 0, LV_PART_KNOB);
    lv_obj_set_ext_click_area(slider, APP_UI_GAP);
    app_ui_guard_slider(slider);
    lv_obj_add_event_cb(slider, callback, LV_EVENT_VALUE_CHANGED, user_data);
    lv_obj_add_event_cb(slider, callback, LV_EVENT_RELEASED, user_data);
    lv_obj_add_event_cb(slider, callback, LV_EVENT_PRESS_LOST, user_data);
    *slider_out = slider;
    return box;
}

lv_obj_t *settings_ui_add_segmented_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    if (row == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 60);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(row, 4, 0);
    lv_obj_set_style_pad_column(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(row, false);
    return row;
}

lv_obj_t *settings_ui_add_meter(lv_obj_t *parent, uint32_t color)
{
    lv_obj_t *meter = lv_bar_create(parent);
    if (meter == NULL)
    {
        return NULL;
    }
    lv_obj_set_width(meter, LV_PCT(100));
    lv_obj_set_height(meter, 10);
    lv_bar_set_range(meter, 0, 100);
    lv_bar_set_value(meter, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(meter, lv_color_hex(APP_UI_COLOR_TRACK),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_opa(meter, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(meter, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(meter, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(meter, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(meter, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_pad_all(meter, 0, LV_PART_MAIN);
    app_ui_make_passive(meter, false);
    return meter;
}

void settings_ui_meter_set(lv_obj_t *meter, int32_t percent)
{
    if (meter == NULL)
    {
        return;
    }
    if (percent < 0)
    {
        percent = 0;
    }
    else if (percent > 100)
    {
        percent = 100;
    }
    lv_bar_set_value(meter, percent, LV_ANIM_OFF);
}

lv_obj_t *settings_ui_add_network_row(lv_obj_t *group, const char *ssid,
                                      const char *note,
                                      app_ui_status_t status,
                                      lv_event_cb_t callback,
                                      void *user_data)
{
    if (group == NULL)
    {
        return NULL;
    }
    lv_obj_t *row = lv_button_create(group);
    if (row == NULL)
    {
        return NULL;
    }
    app_ui_click_only(row);
    _group_row_base(group, row, 72, true);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(row, 2, 0);

    lv_obj_t *name = lv_label_create(row);
    lv_obj_set_width(name, LV_PCT(100));
    lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(name, ssid != NULL ? ssid : "");

    lv_obj_t *detail = lv_label_create(row);
    lv_obj_set_width(detail, LV_PCT(100));
    lv_label_set_long_mode(detail, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(detail, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(detail,
                                lv_color_hex(_status_ink(status)), 0);
    lv_label_set_text(detail, note != NULL ? note : "");

    lv_obj_set_user_data(row, user_data);
    if (callback != NULL)
    {
        lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, user_data);
    }
    return row;
}
