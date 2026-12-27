#define DBG_TAG "home_quick"
#include "mt_log.h"

#include "home_shortcuts_page.h"
#include "home_shortcuts.h"
#include "home_face.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"

typedef struct home_quick_state
{
    app_ui_page_t page;
    lv_obj_t *edit;
    uint32_t generation;
} home_quick_state_t;

_Static_assert(sizeof(home_quick_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Home quick panel exceeds the page arena slot");

static void _home_quick_edit(lv_event_t *event)
{
    (void)event;
    app_ui_request_open_page(APP_MANAGER_ID_HOME, HOME_SHORTCUTS_PAGE_ID);
}

static void _home_quick_launch(lv_event_t *event)
{
    app_ui_request_run(lv_event_get_user_data(event));
}

static void _home_quick_cancel(lv_event_t *event)
{
    lv_indev_t *indev = lv_event_get_indev(event);
    if (indev != NULL)
    {
        /* Swiping over a tile must not also launch that tile. */
        lv_indev_wait_release(indev);
    }
}

static void _home_quick_back(lv_event_t *event)
{
    _home_quick_cancel(event);
    app_ui_request_back();
}

static void _home_quick_build(home_quick_state_t *state)
{
    const app_manager_app_desc_t *catalog[HOME_SHORTCUT_CATALOG_MAX];
    const app_manager_app_desc_t *apps[HOME_SHORTCUT_SLOTS];
    const size_t available = home_shortcut_catalog(catalog, HOME_SHORTCUT_CATALOG_MAX);
    const size_t count = home_shortcut_effective(home_shortcuts_get(), catalog, available,
        apps, HOME_SHORTCUT_SLOTS);
    lv_obj_t *content = state->page.content;
    lv_obj_clean(content);
    lv_obj_t *row = NULL;
    for (size_t index = 0; index < count; ++index)
    {
        if (index % 2U == 0U)
        {
            row = app_ui_button_row_create(content, 0);
            lv_obj_set_gesture_bubble(row, true);
            lv_obj_set_flex_grow(row, 1);
        }
        const app_manager_app_desc_t *app = apps[index];
        lv_obj_t *tile = app_ui_add_icon_tile(row, app->icon_id, LV_SYMBOL_IMAGE,
                                              app->display_name != NULL ? app->display_name : app->name,
                                              _home_quick_launch, (void *)app->id);
        lv_obj_set_gesture_bubble(tile, true);
        lv_obj_set_size(tile, 0, LV_PCT(100));
        lv_obj_set_flex_grow(tile, 1);
    }
    if (count == 0U)
    {
        lv_obj_t *empty = app_ui_add_empty_state(content, "暂无常用应用", NULL);
        lv_obj_set_flex_grow(empty, 1);
    }
    app_ui_icon_button_set(state->edit, count == 0U ? APP_IMAGE_UI_PLUS : APP_IMAGE_UI_EDIT,
                           count == 0U ? LV_SYMBOL_PLUS : LV_SYMBOL_EDIT, APP_UI_BUTTON_SECONDARY);
    lv_obj_set_style_bg_color(state->edit, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    app_ui_icon_button_set_color(state->edit, APP_UI_COLOR_RAIN);
    state->generation = home_shortcuts_generation();
}

static void _home_quick_mount(const app_manager_page_context_t *context)
{
    home_quick_state_t *state = context->state;
    app_ui_page_create_task(&state->page, "常用应用", APP_UI_PAGE_FOCUS);
    state->edit = app_ui_page_set_action(&state->page, APP_IMAGE_UI_EDIT, LV_SYMBOL_EDIT,
                                         _home_quick_edit, NULL);
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_NONE);
    app_ui_make_passive(state->page.content, false);
    lv_obj_set_gesture_bubble(state->page.content, true);
    lv_obj_set_clickable(state->page.root, true);
    lv_obj_add_event_cb(state->page.root, _home_quick_cancel,
                        LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(state->page.root, _home_quick_back,
                        LV_EVENT_GESTURE_RIGHT, NULL);
    _home_quick_build(state);
    home_page_indicator_create(state->page.root, 1U, 0);
}

static void _home_quick_resume(const app_manager_page_context_t *context)
{
    home_quick_state_t *state = context->state;
    if (state->generation != home_shortcuts_generation())
    {
        _home_quick_build(state);
    }
}

static void _home_quick_unmount(const app_manager_page_context_t *context)
{
    home_quick_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
}

static const app_manager_page_ops_t s_quick_ops =
{
    .mount = _home_quick_mount, .resume = _home_quick_resume, .unmount = _home_quick_unmount,
};

const app_manager_page_definition_t home_quick_page_definition =
{
    .ops = &s_quick_ops, .memory_size = sizeof(home_quick_state_t),
};
