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

/* A lone navigation action reads as a button, not a list row: centre its
 * glyph and label as one group while the chevron stays on the trailing edge. */
static lv_obj_t *_home_quick_add_centered_action(lv_obj_t *parent,
        const char *symbol, const char *title,
        lv_event_cb_t callback, void *user_data)
{
    lv_obj_t *button = app_ui_add_action(parent, symbol, title, NULL, callback,
                                         user_data);
    if (button == NULL)
    {
        return NULL;
    }
    /* The base helper is content-sized so two-line rows can grow; this row is
     * one line and must fill the 72 px card so its content can centre. */
    lv_obj_set_height(button, APP_UI_ROW_HEIGHT_TALL);
    lv_obj_t *well = lv_obj_get_child(button, 0);
    lv_obj_t *text = lv_obj_get_child(button, 1);
    lv_obj_t *chevron = lv_obj_get_child(button, 2);
    if (well == NULL || text == NULL || chevron == NULL)
    {
        return button;
    }

    lv_obj_set_flex_grow(text, 0);
    lv_obj_set_width(text, LV_SIZE_CONTENT);
    lv_obj_t *label = lv_obj_get_child(text, 0);
    if (label != NULL)
    {
        lv_obj_set_width(label, LV_SIZE_CONTENT);
    }

    /* Grow the group over the row, then offset its content by the chevron and
     * gap it gives up, so the glyph and label centre on the whole button. */
    lv_obj_t *group = lv_obj_create(button);
    if (group == NULL)
    {
        return button;
    }
    lv_obj_remove_style_all(group);
    lv_obj_set_width(group, 0);
    lv_obj_set_flex_grow(group, 1);
    lv_obj_set_height(group, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(group, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    const int32_t gap = lv_obj_get_style_pad_column(button, 0);
    lv_obj_set_style_pad_column(group, gap, 0);
    lv_obj_set_style_pad_left(group,
                              lv_obj_get_style_width(chevron, 0) + gap, 0);
    app_ui_make_passive(group, false);
    lv_obj_set_parent(well, group);
    lv_obj_set_parent(text, group);
    lv_obj_move_to_index(group, 0);
    return button;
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
    _home_quick_add_centered_action(content,
                                    count == 0U ? LV_SYMBOL_PLUS : LV_SYMBOL_EDIT,
                                    count == 0U ? "添加常用应用" : "编辑常用", _home_quick_edit,
                                    NULL);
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
