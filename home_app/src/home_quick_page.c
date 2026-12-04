#define DBG_TAG "home_quick"
#include "mt_log.h"

#include "home_shortcuts_page.h"
#include "home_shortcuts.h"
#include "app_ui.h"
#include "app_ui_theme.h"

typedef struct home_quick_state
{
    app_ui_page_t page;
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
            row = app_ui_button_row_create(content, LV_SIZE_CONTENT);
            lv_obj_set_style_pad_column(row, APP_UI_GAP, 0);
        }
        const app_manager_app_desc_t *app = apps[index];
        lv_obj_t *tile = app_ui_add_icon_tile(row, app->icon_id, LV_SYMBOL_IMAGE,
                                              app->display_name != NULL ? app->display_name : app->name,
                                              _home_quick_launch, (void *)app->id);
        lv_obj_set_width(tile, 0);
        lv_obj_set_flex_grow(tile, 1);
        lv_obj_set_style_bg_color(tile, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_ver(tile, APP_UI_GAP_TIGHT, 0);
        if (index % 2U == 0U && index + 1U == count)
        {
            lv_obj_t *space = lv_obj_create(row);
            lv_obj_remove_style_all(space);
            lv_obj_set_size(space, 0, 1);
            lv_obj_set_flex_grow(space, 1);
            app_ui_make_passive(space, false);
        }
    }
    if (count == 0U)
    {
        app_ui_add_empty_state(content, "暂无常用应用", NULL);
    }
    app_ui_add_action(content, count == 0U ? LV_SYMBOL_PLUS : LV_SYMBOL_EDIT,
                      count == 0U ? "添加常用应用" : "编辑常用", NULL, _home_quick_edit, NULL);
    state->generation = home_shortcuts_generation();
}

static void _home_quick_mount(const app_manager_page_context_t *context)
{
    home_quick_state_t *state = context->state;
    app_ui_page_create(&state->page, "常用应用", true);
    _home_quick_build(state);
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
