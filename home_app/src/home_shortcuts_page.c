#define DBG_TAG "home_picker"
#include "mt_log.h"

#include "home_shortcuts_page.h"
#include "home_shortcuts.h"
#include "app_ui.h"
#include "app_ui_theme.h"

#include <stdio.h>
#include <string.h>

typedef struct home_picker_state home_picker_state_t;

typedef struct home_choice
{
    home_picker_state_t *owner;
    const app_manager_app_desc_t *app;
    lv_obj_t *row;
    lv_obj_t *name;
    lv_obj_t *mark;
    lv_obj_t *check;
} home_choice_t;

struct home_picker_state
{
    app_ui_page_t page;
    lv_obj_t *notice;
    home_choice_t choices[HOME_SHORTCUT_CATALOG_MAX];
    size_t count;
};

_Static_assert(sizeof(home_picker_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Home shortcut picker exceeds the page arena slot");

static void _home_picker_sync(home_picker_state_t *state, const char *error)
{
    const home_shortcut_prefs_t *prefs = home_shortcuts_get();
    const bool full = prefs->count >= HOME_SHORTCUT_SLOTS;
    char text[32];
    snprintf(text, sizeof(text), "已选 %u/%u", (unsigned)prefs->count, (unsigned)HOME_SHORTCUT_SLOTS);
    app_ui_page_set_subtitle(&state->page, text);
    app_ui_set_status_text(state->notice, error != NULL ? error :
                           full ? "取消一项即可更换" : "", error != NULL ?
                           APP_UI_STATUS_WARNING : APP_UI_STATUS_NEUTRAL);
    for (size_t index = 0; index < state->count; ++index)
    {
        home_choice_t *choice = &state->choices[index];
        const bool selected = home_shortcuts_is_selected(prefs, choice->app->id);
        lv_obj_set_style_text_color(choice->name, lv_color_hex(full && !selected ?
                APP_UI_COLOR_MUTED : APP_UI_COLOR_TEXT), 0);
        lv_obj_set_hidden(choice->check, !selected);
        lv_obj_set_style_border_color(choice->mark, lv_color_hex(selected ?
                APP_UI_COLOR_RAIN : APP_UI_COLOR_MUTED), 0);
        lv_obj_set_style_bg_opa(choice->mark, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        if (selected)
        {
            lv_obj_add_state(choice->row, LV_STATE_CHECKED);
        }
        else
        {
            lv_obj_remove_state(choice->row, LV_STATE_CHECKED);
        }
        if (full && !selected)
        {
            lv_obj_add_state(choice->row, LV_STATE_DISABLED);
        }
        else
        {
            lv_obj_remove_state(choice->row, LV_STATE_DISABLED);
        }
    }
}

static void _home_picker_toggle(lv_event_t *event)
{
    home_choice_t *choice = lv_event_get_user_data(event);
    if (choice == NULL || choice->owner == NULL || choice->app == NULL)
    {
        return;
    }
    const bool selected = home_shortcuts_is_selected(home_shortcuts_get(), choice->app->id);
    const esp_err_t result = home_shortcuts_set_selected(choice->app, !selected);
    _home_picker_sync(choice->owner, result == ESP_OK ? NULL :
                      result == ESP_ERR_INVALID_STATE ? "取消一项即可更换" :
                      "保存失败，重启后可能丢失");
}

static void _home_picker_row(lv_obj_t *list, home_choice_t *choice)
{
    lv_obj_t *row = lv_button_create(list);
    lv_obj_remove_style_all(row);
    app_ui_click_only(row);
    lv_obj_set_size(row, LV_PCT(100), APP_UI_ROW_HEIGHT);
    lv_obj_set_style_pad_left(row, 4, 0);
    lv_obj_set_style_pad_right(row, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_radius(row, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_RAIN_TINT), LV_STATE_CHECKED);
    lv_obj_set_style_border_width(row, 1, LV_STATE_CHECKED);
    lv_obj_set_style_border_color(row, lv_color_hex(APP_UI_COLOR_RAIN), LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(row, _home_picker_toggle, LV_EVENT_CLICKED, choice);
    choice->row = row;
    app_ui_image(row, choice->app->icon_id, LV_SYMBOL_IMAGE, 52);
    lv_obj_t *name = lv_label_create(row);
    choice->name = name;
    lv_obj_set_width(name, 0);
    lv_obj_set_flex_grow(name, 1);
    lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
    app_ui_make_passive(name, false);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(name, choice->app->display_name != NULL ? choice->app->display_name :
                      choice->app->name);
    choice->mark = lv_obj_create(row);
    lv_obj_remove_style_all(choice->mark);
    app_ui_make_passive(choice->mark, false);
    lv_obj_set_size(choice->mark, 24, 24);
    lv_obj_set_style_border_width(choice->mark, 2, 0);
    lv_obj_set_style_radius(choice->mark, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(choice->mark, lv_color_hex(APP_UI_COLOR_RAIN), 0);
    choice->check = app_ui_image(choice->mark, 0, LV_SYMBOL_OK, 20);
    app_ui_icon_set_color(choice->check, APP_UI_COLOR_ON_ACCENT);
    lv_obj_center(choice->check);
}

static void _home_picker_mount(const app_manager_page_context_t *context)
{
    home_picker_state_t *state = context->state;
    const esp_err_t result = home_shortcuts_ensure_loaded();
    const app_manager_app_desc_t *catalog[HOME_SHORTCUT_CATALOG_MAX];
    state->count = home_shortcut_catalog(catalog, HOME_SHORTCUT_CATALOG_MAX);
    app_ui_page_create(&state->page, "编辑常用", true);
    state->notice = app_ui_add_body_label(state->page.header_text, "");
    lv_obj_set_style_text_font(state->notice, app_ui_font(APP_THEME_FONT_SMALL), 0);
    app_ui_page_set_subtitle(&state->page, "");
    lv_obj_move_to_index(state->notice, -1);
    if (state->count != 0U)
    {
        lv_obj_t *list = app_ui_group_create(state->page.content);
        lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_row(list, 4, 0);
        for (size_t index = 0; index < state->count; ++index)
        {
            home_choice_t *choice = &state->choices[index];
            choice->owner = state;
            choice->app = catalog[index];
            _home_picker_row(list, choice);
        }
    }
    else
    {
        app_ui_add_empty_state(state->page.content, "没有可添加的应用", NULL);
    }
    _home_picker_sync(state, result == ESP_OK ? NULL : "读取失败，已使用默认选择");
}

static void _home_picker_unmount(const app_manager_page_context_t *context)
{
    home_picker_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_picker_ops =
{
    .mount = _home_picker_mount, .unmount = _home_picker_unmount,
};

const app_manager_page_definition_t home_shortcuts_page_definition =
{
    .ops = &s_picker_ops, .memory_size = sizeof(home_picker_state_t),
};
