#define DBG_TAG "settings_keys"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "settings_keys_page.h"

#define SETTINGS_KEYS_COUNT 2U

typedef struct settings_keys_row_ctx
{
    struct settings_keys_state *state;
    app_manager_key_gesture_t gesture;
} settings_keys_row_ctx_t;

typedef struct settings_keys_state
{
    app_ui_page_t page;
    lv_obj_t *key_chips[SETTINGS_KEYS_COUNT];
    lv_obj_t *value_labels[APP_MANAGER_KEY_GESTURE_COUNT];
    lv_obj_t *confirm_sheet;
    settings_keys_row_ctx_t row_ctx[APP_MANAGER_KEY_GESTURE_COUNT];
    app_manager_key_t selected_key;
    bool ai_key;
} settings_keys_state_t;

typedef struct settings_keys_picker_row
{
    lv_obj_t *row;
    lv_obj_t *mark;
    app_manager_key_action_t action;
} settings_keys_picker_row_t;

typedef struct settings_keys_picker_state
{
    app_ui_page_t page;
    settings_keys_picker_row_t rows[APP_MANAGER_KEY_ACTION_COUNT];
} settings_keys_picker_state_t;

_Static_assert(sizeof(settings_keys_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Keys page state exceeds the lifecycle arena slot");
_Static_assert(sizeof(settings_keys_picker_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Keys picker state exceeds the lifecycle arena slot");

static const char *const s_gesture_text[APP_MANAGER_KEY_GESTURE_COUNT] =
{
    "单击", "双击", "长按",
};

static const char *const s_key_text[SETTINGS_KEYS_COUNT] =
{
    "主页键", "电源键",
};

static const char *const s_action_text[APP_MANAGER_KEY_ACTION_COUNT] =
{
    "无操作",
    "系统主页",
    "返回上一级",
    "控制中心",
    "最近任务",
    "开关屏幕",
    "亮度 +",
    "亮度 -",
    "音量 +",
    "音量 -",
    "切换静音",
    "电源菜单",
};

static app_manager_key_t s_selected_key = APP_MANAGER_KEY_HOME;
static app_manager_key_t s_editing_key;
static app_manager_key_gesture_t s_editing_gesture;
static bool s_saved_pending;

void settings_keys_reset_selection(void)
{
    s_selected_key = APP_MANAGER_KEY_HOME;
    s_saved_pending = false;
}

static const char *_action_text(app_manager_key_action_t action)
{
    if ((unsigned)action >= (unsigned)APP_MANAGER_KEY_ACTION_COUNT)
    {
        return "未知";
    }
    return s_action_text[action];
}

static bool _keys_ai_key_enabled(void)
{
    const app_manager_device_info_t *device_info =
        app_manager_get_device_info();
    return device_info != NULL && device_info->ai_key;
}

static const char *_keys_key_text(app_manager_key_t key, bool ai_key)
{
    if (ai_key)
    {
        return "AI 键";
    }
    return s_key_text[key == APP_MANAGER_KEY_POWER ? 1U : 0U];
}

static lv_obj_t *_keys_row_create(lv_obj_t *group, const char *title,
                                  lv_event_cb_t callback, void *user_data,
                                  lv_obj_t **value_out, bool chevron)
{
    lv_obj_t *row = lv_button_create(group);
    if (row == NULL)
    {
        return NULL;
    }
    app_ui_click_only(row);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, APP_UI_VALUE_ROW_HEIGHT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_right(row, 8, 0);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_radius(row, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    if (lv_obj_get_child_count(group) > 0U)
    {
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(APP_UI_COLOR_HAIRLINE),
                                      0);
        lv_obj_set_style_border_opa(row, LV_OPA_COVER, 0);
    }
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, user_data);

    lv_obj_t *label = lv_label_create(row);
    lv_obj_set_style_text_font(label, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(label, title);

    lv_obj_t *value = lv_label_create(row);
    lv_obj_set_width(value, 0);
    lv_obj_set_flex_grow(value, 1);
    lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(value, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(value, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(value, "");
    if (value_out != NULL)
    {
        *value_out = value;
    }

    if (chevron)
    {
        app_ui_icon_set_color(
            app_ui_image(row, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 20),
            APP_UI_COLOR_FAINT);
    }
    return row;
}

static void _keys_sync(settings_keys_state_t *state)
{
    if (state->ai_key)
    {
        state->selected_key = APP_MANAGER_KEY_HOME;
    }
    const size_t key_count = state->ai_key ? 1U : SETTINGS_KEYS_COUNT;
    const size_t selected =
        state->selected_key == APP_MANAGER_KEY_POWER ? 1U : 0U;
    for (size_t index = 0U; index < key_count; ++index)
    {
        if (state->key_chips[index] != NULL)
        {
            app_ui_chip_set_selected(state->key_chips[index],
                                     index == selected);
        }
    }
    for (size_t gesture = 0U; gesture < APP_MANAGER_KEY_GESTURE_COUNT;
            ++gesture)
    {
        app_manager_key_action_t action = APP_MANAGER_KEY_ACTION_NONE;
        if (app_manager_key_binding_get(state->selected_key,
                                        (app_manager_key_gesture_t)gesture,
                                        &action) != ESP_OK)
        {
            action = APP_MANAGER_KEY_ACTION_NONE;
        }
        lv_label_set_text(state->value_labels[gesture], _action_text(action));
    }
}

static void _keys_chip_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_keys_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_target(event);
    app_manager_key_t key = APP_MANAGER_KEY_HOME;
    if (!state->ai_key && state->key_chips[1] != NULL &&
            target == state->key_chips[1])
    {
        key = APP_MANAGER_KEY_POWER;
    }
    s_selected_key = key;
    state->selected_key = key;
    _keys_sync(state);
}

static void _keys_row_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    const settings_keys_row_ctx_t *ctx = lv_event_get_user_data(event);
    if (ctx == NULL || ctx->state == NULL)
    {
        return;
    }
    s_editing_key = ctx->state->ai_key ?
                    APP_MANAGER_KEY_HOME : ctx->state->selected_key;
    s_editing_gesture = ctx->gesture;
    app_ui_request_open_page(APP_MANAGER_ID_SETTINGS,
                             SETTINGS_PAGE_KEYS_PICKER);
}

static void _keys_reset_cancel(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_keys_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->confirm_sheet == NULL)
    {
        return;
    }
    app_ui_sheet_dismiss(state->confirm_sheet);
    state->confirm_sheet = NULL;
}

static void _keys_reset_confirm(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_keys_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }
    const esp_err_t result = app_manager_key_binding_reset_defaults();
    (void)app_ui_toast_show(state->page.root,
                            result == ESP_OK ? "已恢复默认" : "恢复失败");
    _keys_sync(state);
}

static void _keys_reset_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_keys_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->confirm_sheet != NULL)
    {
        return;
    }
    state->confirm_sheet = app_ui_sheet_open(
                               state->page.root, "恢复默认按键",
                               state->ai_key ?
                               "AI 键的单击、双击、长按将恢复默认行为。" :
                               "主页键和电源键的单击、双击、长按将恢复默认行为。");
    if (state->confirm_sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->confirm_sheet, "恢复默认", false,
                                  _keys_reset_confirm, state);
    (void)app_ui_sheet_add_action(state->confirm_sheet, "取消", false,
                                  _keys_reset_cancel, state);
}

static void _keys_mount(const app_manager_page_context_t *context)
{
    settings_keys_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->ai_key = _keys_ai_key_enabled();
    s_editing_key = APP_MANAGER_KEY_HOME;
    s_editing_gesture = APP_MANAGER_KEY_GESTURE_SINGLE;

    app_ui_page_create(&state->page, "按键设置", true);
    lv_obj_set_style_pad_row(state->page.content, APP_UI_GAP_TIGHT, 0);

    lv_obj_t *key_row = settings_ui_add_segmented_row(state->page.content);
    const size_t key_count = state->ai_key ? 1U : SETTINGS_KEYS_COUNT;
    for (size_t index = 0U; index < key_count; ++index)
    {
        const app_manager_key_t key = index == 0U ?
                                      APP_MANAGER_KEY_HOME :
                                      APP_MANAGER_KEY_POWER;
        state->key_chips[index] = app_ui_chip_create(
                                      key_row,
                                      _keys_key_text(key, state->ai_key),
                                      _keys_chip_event, state);
    }
    if (state->ai_key)
    {
        lv_obj_t *hint = app_ui_add_body_label(
                             state->page.content,
                             "电源键由硬件控制，仅用于开关机。");
        lv_obj_set_style_text_font(hint, app_ui_font(APP_THEME_FONT_SMALL), 0);
        lv_obj_set_style_text_color(hint, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    }

    lv_obj_t *group = app_ui_group_create(state->page.content);
    for (size_t gesture = 0U; gesture < APP_MANAGER_KEY_GESTURE_COUNT;
            ++gesture)
    {
        state->row_ctx[gesture].state = state;
        state->row_ctx[gesture].gesture =
            (app_manager_key_gesture_t)gesture;
        (void)_keys_row_create(group, s_gesture_text[gesture],
                               _keys_row_event,
                               &state->row_ctx[gesture],
                               &state->value_labels[gesture], true);
    }

    lv_obj_t *footer = app_ui_button_row_create(state->page.content,
        APP_UI_CHIP_HEIGHT);
    (void)app_ui_button_create(footer, "恢复默认", _keys_reset_event, state);

    state->selected_key = state->ai_key ?
                          APP_MANAGER_KEY_HOME : s_selected_key;
    s_selected_key = state->selected_key;
    _keys_sync(state);
    if (s_saved_pending)
    {
        s_saved_pending = false;
        (void)app_ui_toast_show(state->page.root, "已保存");
    }
}

static void _keys_resume(const app_manager_page_context_t *context)
{
    settings_keys_state_t *state = context->state;
    _keys_sync(state);
    if (s_saved_pending)
    {
        s_saved_pending = false;
        (void)app_ui_toast_show(state->page.root, "已保存");
    }
}

static void _keys_unmount(const app_manager_page_context_t *context)
{
    settings_keys_state_t *state = context->state;
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_settings_keys_ops =
{
    .mount = _keys_mount,
    .resume = _keys_resume,
    .unmount = _keys_unmount,
};

const app_manager_page_definition_t settings_keys_page_definition =
{
    .ops = &s_settings_keys_ops,
    .memory_size = sizeof(settings_keys_state_t),
};

static void _picker_select_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_keys_picker_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_target(event);
    app_manager_key_action_t action = APP_MANAGER_KEY_ACTION_NONE;
    bool found = false;
    for (size_t index = 0U; index < APP_MANAGER_KEY_ACTION_COUNT; ++index)
    {
        if (state->rows[index].row == target)
        {
            action = state->rows[index].action;
            found = true;
            break;
        }
    }
    if (!found || !app_manager_key_action_is_supported(action))
    {
        return;
    }
    const esp_err_t result = app_manager_key_binding_set(
                                 s_editing_key, s_editing_gesture, action);
    if (result == ESP_OK)
    {
        s_saved_pending = true;
        app_ui_request_back();
    }
    else
    {
        (void)app_ui_toast_show(state->page.root, "保存失败");
    }
}

static void _picker_mount(const app_manager_page_context_t *context)
{
    settings_keys_picker_state_t *state = context->state;
    memset(state, 0, sizeof(*state));

    app_ui_page_create(&state->page, "选择动作", true);
    lv_obj_set_style_pad_row(state->page.content, APP_UI_GAP_TIGHT, 0);

    const char *key_name =
        _keys_key_text(s_editing_key, _keys_ai_key_enabled());
    const char *gesture_name =
        (unsigned)s_editing_gesture < (unsigned)APP_MANAGER_KEY_GESTURE_COUNT ?
        s_gesture_text[s_editing_gesture] : s_gesture_text[0];
    char caption[32];
    (void)snprintf(caption, sizeof(caption), "%s · %s", key_name, gesture_name);
    app_ui_page_set_subtitle(&state->page, caption);

    bool has_unsupported = false;
    for (size_t index = 0U; index < APP_MANAGER_KEY_ACTION_COUNT; ++index)
    {
        if (!app_manager_key_action_is_supported(
                    (app_manager_key_action_t)index))
        {
            has_unsupported = true;
            break;
        }
    }
    if (has_unsupported)
    {
        lv_obj_t *hint = app_ui_add_body_label(state->page.content,
                                               "灰色动作当前不可用");
        lv_obj_set_style_text_font(hint, app_ui_font(APP_THEME_FONT_SMALL), 0);
        lv_obj_set_style_text_color(hint, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    }

    app_manager_key_action_t current = APP_MANAGER_KEY_ACTION_NONE;
    (void)app_manager_key_binding_get(s_editing_key, s_editing_gesture,
                                      &current);

    lv_obj_t *group = app_ui_group_create(state->page.content);
    for (size_t index = 0U; index < APP_MANAGER_KEY_ACTION_COUNT; ++index)
    {
        const app_manager_key_action_t action =
            (app_manager_key_action_t)index;
        settings_keys_picker_row_t *row = &state->rows[index];
        row->action = action;
        row->row = _keys_row_create(group, _action_text(action),
                                    _picker_select_event, state, NULL, false);
        if (row->row == NULL)
        {
            continue;
        }
        if (!app_manager_key_action_is_supported(action))
        {
            lv_obj_add_state(row->row, LV_STATE_DISABLED);
            lv_obj_set_style_text_color(
                lv_obj_get_child(row->row, 0),
                lv_color_hex(APP_UI_COLOR_FAINT), 0);
        }
        lv_obj_t *value = lv_obj_get_child(row->row, 1);
        if (value != NULL)
        {
            lv_obj_set_flex_grow(value, 1);
            lv_label_set_text(value, action == current ? "已选" : "");
            lv_obj_set_style_text_color(
                value,
                lv_color_hex(action == current ? APP_UI_COLOR_RAIN :
                             APP_UI_COLOR_TEXT), 0);
            row->mark = value;
        }
    }
}

static void _picker_unmount(const app_manager_page_context_t *context)
{
    app_ui_page_destroy(&((settings_keys_picker_state_t *)context->state)->page);
    memset(context->state, 0, sizeof(settings_keys_picker_state_t));
}

static const app_manager_page_ops_t s_settings_keys_picker_ops =
{
    .mount = _picker_mount,
    .unmount = _picker_unmount,
};

const app_manager_page_definition_t settings_keys_picker_page_definition =
{
    .ops = &s_settings_keys_picker_ops,
    .memory_size = sizeof(settings_keys_picker_state_t),
};
