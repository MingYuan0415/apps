#define DBG_TAG "menu_app"
#include "mt_log.h"

#include "app_manager.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define MENU_SIDE_PAD       6
#define MENU_WIDE_TILE_MIN  108

typedef struct menu_page_state
{
    lv_obj_t *root;
} menu_page_state_t;

static bool _menu_skip_descriptor(const app_manager_app_desc_t *descriptor)
{
    if (descriptor == NULL || descriptor->id == NULL ||
            descriptor->root_page_id == NULL ||
            (descriptor->flags & APP_MANAGER_APP_FLAG_HIDDEN) != 0U)
    {
        return true;
    }
    return strcmp(descriptor->id, APP_MANAGER_ID_HOME) == 0 ||
           strcmp(descriptor->id, APP_MANAGER_ID_MENU) == 0;
}

static uint16_t _menu_order(const app_manager_app_desc_t *descriptor)
{
    return descriptor->launcher_order == 0U ? UINT16_MAX :
           descriptor->launcher_order;
}

static void _menu_open_app(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        app_ui_request_run(lv_event_get_user_data(event));
    }
}

static bool _menu_add_entry(lv_obj_t *grid, const app_manager_app_desc_t *app,
                            int32_t tile_width)
{
    const char *name = app->display_name != NULL ? app->display_name : app->name;
    lv_obj_t *tile = app_ui_add_icon_tile(grid, app->icon_id, LV_SYMBOL_IMAGE,
                                          name, _menu_open_app, (void *)app->id);
    if (tile == NULL)
    {
        return false;
    }
    lv_obj_set_width(tile, tile_width);
    return true;
}

static void _menu_mount(const app_manager_page_context_t *context)
{
    menu_page_state_t *state = context->state;
    state->root = app_ui_root_create(context->screen, APP_UI_COLOR_BACKGROUND);
    if (state->root == NULL)
    {
        return;
    }
    lv_obj_set_flex_flow(state->root, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *content = lv_obj_create(state->root);
    lv_obj_remove_style_all(content);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_height(content, 0);
    lv_obj_set_flex_grow(content, 1);
    const int32_t side_pad = app_ui_safe_edge(APP_UI_SAFE_LEFT, MENU_SIDE_PAD);
    const int32_t grid_width = lv_obj_get_width(context->screen) - 2 * side_pad;
    const bool wide = grid_width >= 4 * MENU_WIDE_TILE_MIN;
    const int32_t tile_width = wide ? LV_PCT(25) : LV_PCT(33);
    lv_obj_set_style_pad_hor(content, side_pad, 0);
    lv_obj_set_style_pad_top(content, app_ui_safe_edge(APP_UI_SAFE_TOP, 0), 0);
    lv_obj_set_style_pad_row(content, 0, 0);
    lv_obj_set_style_pad_bottom(content, app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 4), 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    app_ui_make_passive(content, true);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);

    lv_obj_t *header = app_ui_button_row_create(content, 56);
    lv_obj_set_style_pad_left(header, 10, 0);
    lv_obj_set_style_pad_right(header, 10, 0);
    lv_obj_set_style_pad_column(header, 6, 0);
    (void)app_ui_back_create(header, APP_UI_COLOR_TEXT);
    lv_obj_t *title = lv_label_create(header);
    lv_obj_set_flex_grow(title, 1);
    lv_obj_set_style_text_font(title, app_ui_font(APP_THEME_FONT_HEAD), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(title, "应用");

    size_t registry_count = 0U;
    const app_manager_app_desc_t *scan = app_manager_builtin_list_open();
    while (scan != NULL)
    {
        if (!_menu_skip_descriptor(scan))
        {
            ++registry_count;
        }
        scan = app_manager_builtin_list_get_next(scan);
    }
    const app_manager_app_desc_t **ordered = registry_count == 0U ? NULL :
        calloc(registry_count, sizeof(*ordered));
    if (registry_count != 0U && ordered == NULL)
    {
        (void)app_ui_add_empty_state(content, "应用目录内存不足", NULL);
        LOG_W("application menu allocation failed: count=%u",
              (unsigned)registry_count);
        return;
    }
    size_t count = 0U;
    const app_manager_app_desc_t *descriptor = app_manager_builtin_list_open();
    while (descriptor != NULL)
    {
        if (!_menu_skip_descriptor(descriptor))
        {
            size_t insert = count++;
            while (insert > 0U &&
                    _menu_order(ordered[insert - 1U]) >
                    _menu_order(descriptor))
            {
                ordered[insert] = ordered[insert - 1U];
                --insert;
            }
            ordered[insert] = descriptor;
        }
        descriptor = app_manager_builtin_list_get_next(descriptor);
    }

    if (count == 0U)
    {
        (void)app_ui_add_empty_state(content, "暂无可用应用", NULL);
        free(ordered);
        return;
    }
    size_t rendered = 0U;
    for (size_t index = 0U; index < count; ++index)
    {
        if (_menu_add_entry(content, ordered[index], tile_width))
        {
            ++rendered;
        }
    }
    free(ordered);
    if (rendered == 0U)
    {
        (void)app_ui_add_empty_state(content, "应用目录加载失败", NULL);
        LOG_W("application menu tile creation failed: count=%u",
              (unsigned)count);
        return;
    }
    char count_text[24];
    (void)snprintf(count_text, sizeof(count_text), "共 %u 个",
                   (unsigned)rendered);
    lv_obj_t *subtitle = lv_label_create(header);
    lv_obj_set_style_text_font(subtitle, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(subtitle, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(subtitle, count_text);
}

static void _menu_unmount(const app_manager_page_context_t *context)
{
    menu_page_state_t *state = context->state;
    lv_obj_delete(state->root);
    state->root = NULL;
}

static const app_manager_page_ops_t s_menu_root_ops =
{
    .mount = _menu_mount,
    .unmount = _menu_unmount,
};

static const app_manager_page_definition_t s_menu_root_definition =
{
    .ops = &s_menu_root_ops,
    .memory_size = sizeof(menu_page_state_t),
};

static const app_manager_page_route_t s_menu_routes[] =
{
    {
        .page_id = "root",
        .definition = &s_menu_root_definition,
        .user_data = NULL,
    },
};

APP_MANAGER_APP_EXPORT_META(menu, APP_IMAGE_MENU_ICON, "应用",
                            APP_MANAGER_ID_MENU, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_menu_routes, 5U,
                            "全部功能");

#ifdef MENU_APP_TESTING
const app_manager_page_definition_t *menu_app_test_root_definition(void)
{
    return &s_menu_root_definition;
}
#endif
