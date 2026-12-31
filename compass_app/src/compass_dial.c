#include "compass_dial.h"

#include "app_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define COMPASS_CASE_SIZE 362
#define COMPASS_MARK_RADIUS 133
#define COMPASS_CENTRE_Y 4
#define COMPASS_RAD_PER_DEG 0.01745329252F
#define COMPASS_INK 0xF0F6F9
#define COMPASS_MUTED 0xA1B9CA
#define COMPASS_ACCENT 0xFFBA80
#define COMPASS_NORTH 0xFF796B
#define COMPASS_BASE 0x070E16

static lv_obj_t *_compass_label(lv_obj_t *parent, const char *text, app_theme_font_id_t font,
                                uint32_t color, int y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, app_ui_font(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    app_ui_make_passive(label, false);
    return label;
}

static lv_obj_t *_compass_layer(lv_obj_t *parent, int size)
{
    lv_obj_t *layer = lv_obj_create(parent);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, size, size);
    lv_obj_center(layer);
    app_ui_make_passive(layer, false);
    return layer;
}

static lv_obj_t *_compass_button(lv_obj_t *parent, lv_event_cb_t action, void *data, bool primary)
{
    lv_obj_t *button = app_ui_button_target_create(parent, primary ? 202 : 106, 76, action, data);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(button, primary ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button, lv_color_hex(COMPASS_ACCENT), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(primary ? 0xE29A69 : 0x2B303B), LV_STATE_PRESSED);
    return button;
}

static lv_point_precise_t _compass_point(int cx, int cy, float x, float y)
{
    const lv_point_precise_t point = {cx + (int)lroundf(x), cy + (int)lroundf(y)};
    return point;
}

/* Each tip has two facets. The north tip points counterclockwise from
 * the stationary upper index as the user turns clockwise. */
static void _compass_needle(lv_event_t *event)
{
    const compass_dial_t *dial = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(dial->rose, &area);
    const int cx = area.x1 + COMPASS_CASE_SIZE / 2;
    const int cy = area.y1 + COMPASS_CASE_SIZE / 2;
    const float angle = dial->degrees * COMPASS_RAD_PER_DEG;
    const float dx = -sinf(angle);
    const float dy = -cosf(angle);
    lv_draw_triangle_dsc_t triangle;
    lv_draw_triangle_dsc_init(&triangle);
    const uint32_t colors[] = {COMPASS_NORTH, 0xE54440, 0xCEF1F7, 0x6494AA};
    for (unsigned i = 0; i < 2; ++i)
    {
        const float side = i == 0 ? 1.0F : -1.0F;
        triangle.p[0] = _compass_point(cx, cy, side * dx * 112, side * dy * 112);
        triangle.p[1] = _compass_point(cx, cy, side * dx * 81, side * dy * 81);
        for (unsigned j = 0; j < 2; ++j)
        {
            const float width = j == 0 ? 10.0F : -10.0F;
            triangle.p[2] = _compass_point(cx, cy, side * (dx * 87 + dy * width),
                                           side * (dy * 87 - dx * width));
            triangle.color = lv_color_hex(colors[i * 2 + j]);
            lv_draw_triangle(layer, &triangle);
        }
    }
}

static void _compass_build_rose(compass_dial_t *dial, lv_obj_t *face)
{
    static const char *const marks[] = {"N", "45", "E", "135", "S", "225", "W", "315"};
    dial->rose = _compass_layer(face, COMPASS_CASE_SIZE);
    lv_obj_add_event_cb(dial->rose, _compass_needle, LV_EVENT_DRAW_MAIN, dial);
    for (unsigned i = 0; i < 8; ++i)
    {
        const uint32_t ink = i == 0 ? COMPASS_NORTH : (i % 2 ? COMPASS_MUTED : COMPASS_INK);
        dial->marks[i] = _compass_label(dial->rose, marks[i], i % 2 ? APP_THEME_FONT_SMALL :
                                        APP_THEME_FONT_HEAD, ink, 0);
    }
    /* This sight remains fixed to the top edge of the case. */
    lv_obj_t *index = _compass_layer(dial->rose, 5);
    lv_obj_set_height(index, 26);
    lv_obj_set_style_radius(index, 3, 0);
    lv_obj_set_style_bg_color(index, lv_color_hex(COMPASS_ACCENT), 0);
    lv_obj_set_style_bg_opa(index, LV_OPA_COVER, 0);
    lv_obj_align(index, LV_ALIGN_TOP_MID, 0, 0);
    dial->angle = _compass_label(dial->rose, "", APP_THEME_FONT_TITLE, COMPASS_INK, -15);
    dial->direction = _compass_label(dial->rose, "", APP_THEME_FONT_HEAD, COMPASS_ACCENT, 40);
    lv_obj_set_hidden(dial->rose, true);
}

void compass_dial_create(compass_dial_t *dial, lv_obj_t *screen, lv_event_cb_t action,
                         void *user_data)
{
    *dial = (compass_dial_t)
    {
        .degrees = 360U,
        .progress_degrees = -2
    };
    lv_obj_t *root = app_ui_root_create(screen, COMPASS_BASE);
    dial->root = root;
    lv_obj_t *back = app_ui_back_create(root, COMPASS_INK);
    lv_obj_set_size(back, 76, 76);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, app_ui_safe_edge(APP_UI_SAFE_LEFT, 4),
                 app_ui_safe_edge(APP_UI_SAFE_TOP, 0));
    lv_obj_t *title = _compass_label(root, "指南针", APP_THEME_FONT_HEAD, COMPASS_INK, -204);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, app_ui_safe_edge(APP_UI_SAFE_TOP, 18));
    dial->action = _compass_button(root, action, user_data, false);
    lv_obj_align(dial->action, LV_ALIGN_TOP_RIGHT,
                 -app_ui_safe_edge(APP_UI_SAFE_RIGHT, 6),
                 app_ui_safe_edge(APP_UI_SAFE_TOP, 0));
    dial->action_label = _compass_label(dial->action, "", APP_THEME_FONT_BODY, COMPASS_ACCENT, 0);

    lv_obj_t *face = _compass_layer(root, COMPASS_CASE_SIZE);
    lv_obj_align(face, LV_ALIGN_CENTER, 0, COMPASS_CENTRE_Y);
    lv_obj_set_style_radius(face, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(face, lv_color_hex(0x0D1B28), 0);
    lv_obj_set_style_bg_opa(face, LV_OPA_COVER, 0);
    dial->ticks = app_ui_round_ticks_create(face, 72, 6);
    lv_obj_set_style_pad_all(dial->ticks, 7, 0);
    lv_obj_set_style_length(dial->ticks, 9, LV_PART_ITEMS);
    lv_obj_set_style_line_width(dial->ticks, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(dial->ticks, lv_color_hex(0x72899E), LV_PART_ITEMS);
    lv_obj_set_style_length(dial->ticks, 20, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(dial->ticks, 3, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(dial->ticks, lv_color_hex(COMPASS_INK), LV_PART_INDICATOR);
    _compass_build_rose(dial, face);
    dial->prompt = _compass_layer(face, COMPASS_CASE_SIZE);
    dial->progress = app_ui_ring_create(dial->prompt, 300, 5, 0x294358);
    lv_obj_center(dial->progress);
    lv_obj_set_style_arc_color(dial->progress, lv_color_hex(COMPASS_ACCENT), LV_PART_INDICATOR);
    dial->headline = _compass_label(dial->prompt, "", APP_THEME_FONT_BIGL, COMPASS_INK, -24);
    dial->detail = _compass_label(dial->prompt, "", APP_THEME_FONT_BODY, COMPASS_MUTED, 24);
    dial->primary = _compass_button(dial->prompt, action, user_data, true);
    lv_obj_align(dial->primary, LV_ALIGN_CENTER, 0, 68);
    dial->primary_label = _compass_label(dial->primary, "", APP_THEME_FONT_BODY, 0x30190B, 0);
    dial->footer = _compass_label(root, "", APP_THEME_FONT_BODY, COMPASS_MUTED, 210);
    lv_obj_align(dial->footer, LV_ALIGN_BOTTOM_MID, 0,
                 -app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 15));
}

static void _compass_rotate_card(compass_dial_t *dial, unsigned degrees)
{
    static const char *const directions[] =
    {
        "北", "东北", "东", "东南", "南", "西南", "西", "西北"
    };
    dial->degrees = degrees;
    lv_scale_set_rotation(dial->ticks, 270 - (int)degrees);
    for (unsigned i = 0; i < 8; ++i)
    {
        const float angle = ((int)i * 45 - (int)degrees) * COMPASS_RAD_PER_DEG;
        const int x = (int)lroundf(sinf(angle) * COMPASS_MARK_RADIUS);
        const int y = -(int)lroundf(cosf(angle) * COMPASS_MARK_RADIUS);
        lv_obj_align(dial->marks[i], LV_ALIGN_CENTER, x, y);
    }
    char text[16];
    (void)snprintf(text, sizeof(text), "%u°", degrees);
    app_ui_label_set_text_if(dial->angle, text);
    app_ui_label_set_text_if(dial->direction, directions[((degrees + 22U) / 45U) % 8U]);
    lv_obj_invalidate(dial->rose);
}

void compass_dial_bearing(compass_dial_t *dial, unsigned degrees, unsigned field, bool single)
{
    if (!dial->live)
    {
        dial->live = true;
        dial->field = 0U;
        lv_obj_set_hidden(dial->prompt, true);
        lv_obj_set_hidden(dial->rose, false);
        lv_obj_set_hidden(dial->action, false);
        app_ui_label_set_text_if(dial->action_label, "校准");
    }
    if (dial->degrees != degrees)
    {
        _compass_rotate_card(dial, degrees);
    }
    if (field != dial->field || single != dial->single)
    {
        char text[60];
        (void)snprintf(text, sizeof(text), "%s磁北  ·  %u µT", single ? "单传感器  ·  " : "", field);
        app_ui_label_set_text_if(dial->footer, text);
        dial->field = field;
        dial->single = single;
    }
}

void compass_dial_prompt(compass_dial_t *dial, const char *headline, const char *detail,
                         const char *primary, const char *action, int progress_degrees)
{
    /* Passive polling must not keep invalidating a stationary dial. */
    if (!dial->live && dial->progress_degrees == progress_degrees &&
            strcmp(lv_label_get_text(dial->headline), headline) == 0 &&
            strcmp(lv_label_get_text(dial->detail), detail) == 0 &&
            strcmp(lv_label_get_text(dial->action_label), action ? action : "") == 0 &&
            strcmp(lv_label_get_text(dial->primary_label), primary ? primary : "") == 0)
    {
        return;
    }
    dial->progress_degrees = progress_degrees;
    if (dial->live)
    {
        dial->live = false;
        dial->degrees = 360U;
        lv_obj_set_hidden(dial->rose, true);
        lv_obj_set_hidden(dial->prompt, false);
        lv_scale_set_rotation(dial->ticks, 270);
    }
    lv_obj_set_hidden(dial->action, action == NULL);
    lv_obj_set_hidden(dial->primary, primary == NULL);
    lv_obj_set_hidden(dial->progress, progress_degrees < 0);
    if (progress_degrees >= 0)
    {
        lv_arc_set_angles(dial->progress, 0, progress_degrees);
    }
    app_ui_label_set_text_if(dial->action_label, action ? action : "");
    app_ui_label_set_text_if(dial->primary_label, primary ? primary : "");
    app_ui_label_set_text_if(dial->headline, headline);
    app_ui_label_set_text_if(dial->detail, detail);
    lv_obj_align(dial->headline, LV_ALIGN_CENTER, 0, primary ? -68 : -24);
    lv_obj_align(dial->detail, LV_ALIGN_CENTER, 0, primary ? -16 : 26);
    const char *footer = "远离磁铁和金属物体";
    if (progress_degrees >= 0)
    {
        footer = "保持姿势，绕竖直轴慢转";
    }
    app_ui_label_set_text_if(dial->footer, footer);
}
