#include "settings_app_internal.h"
#include "battery_service.h"

#define BATTERY_OPTIONS_THRESHOLD_COUNT 4U

enum
{
    BATTERY_OPTIONS_CONFIRM_NONE,
    BATTERY_OPTIONS_CONFIRM_TRACK,
    BATTERY_OPTIONS_CONFIRM_CLEAR,
};

typedef struct battery_options_state
{
    app_ui_page_t page;
    lv_obj_t *automatic_switch, *threshold_row, *threshold_value;
    lv_obj_t *low_switch, *full_switch, *track_switch;
    lv_obj_t *status_label, *sheet, *exit_rule;
    lv_timer_t *timer;
    battery_preferences_t prefs;
    uint8_t confirm_action;
    bool saving;
    bool clear_pending;
    bool restore_pending;
} battery_options_state_t;

_Static_assert(sizeof(battery_options_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Battery options state exceeds the lifecycle arena slot");

static const uint8_t k_thresholds[BATTERY_OPTIONS_THRESHOLD_COUNT] = {10U, 15U, 20U, 30U};

static void _battery_options_dismiss(battery_options_state_t *state)
{
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _battery_options_sync(battery_options_state_t *state)
{
    lv_obj_set_state(state->automatic_switch, LV_STATE_CHECKED, state->prefs.automatic);
    lv_obj_set_state(state->low_switch, LV_STATE_CHECKED, state->prefs.low_alert);
    lv_obj_set_state(state->full_switch, LV_STATE_CHECKED, state->prefs.full_alert);
    lv_obj_set_state(state->track_switch, LV_STATE_CHECKED, state->prefs.track_apps);
    lv_obj_set_hidden(state->threshold_row, !state->prefs.automatic);
    lv_obj_set_hidden(state->exit_rule, !state->prefs.automatic);
    char text[80];
    (void)snprintf(text, sizeof(text), "%u%%", (unsigned)state->prefs.threshold);
    app_ui_label_set_text_if(state->threshold_value, text);
    (void)snprintf(text, sizeof(text), "充电或回升至 %u%% 时退出", (unsigned)state->prefs.threshold + 5U);
    app_ui_label_set_text_if(state->exit_rule, text);
}

static void _battery_options_commit(battery_options_state_t *state, const battery_preferences_t *prefs)
{
    if (battery_service_configure(prefs, false) != ESP_OK)
    {
        state->saving = false;
        app_ui_set_status_text(state->status_label, "保存失败", APP_UI_STATUS_ERROR);
        (void)app_ui_toast_show(state->page.root, "设置失败，请重试");
    }
    else
    {
        state->prefs = *prefs;
        state->saving = true;
        app_ui_set_status_text(state->status_label, "正在保存", APP_UI_STATUS_ACCENT);
    }
    _battery_options_sync(state);
}

static void _battery_options_poll(battery_options_state_t *state)
{
    battery_status_t status;
    if (battery_service_status(&status) != ESP_OK)
    {
        app_ui_set_status_text(state->status_label, "电池管理暂不可用", APP_UI_STATUS_WARNING);
        return;
    }
    if (status.history_unavailable)
    {
        state->restore_pending = true;
        app_ui_set_status_text(state->status_label, "旧记录读取失败，已保留并重试", APP_UI_STATUS_WARNING);
    }
    else if (status.save_failed)
    {
        if (!state->saving || strcmp(lv_label_get_text(state->status_label), "保存失败，稍后重试"))
        {
            (void)app_ui_toast_show(state->page.root, "保存失败，稍后重试");
        }
        state->saving = true;
        app_ui_set_status_text(state->status_label, "保存失败，稍后重试", APP_UI_STATUS_WARNING);
    }
    else if (state->saving && !status.save_pending)
    {
        state->saving = false;
        state->restore_pending = false;
        app_ui_set_status_text(state->status_label, "已保存", APP_UI_STATUS_SUCCESS);
        if (state->clear_pending)
        {
            state->clear_pending = false;
            (void)app_ui_toast_show(state->page.root, "用量记录已清除");
        }
    }
    else if (state->restore_pending)
    {
        state->restore_pending = false;
        app_ui_set_status_text(state->status_label, "记录已恢复", APP_UI_STATUS_SUCCESS);
    }
    if (!state->saving)
    {
        state->prefs = status.prefs;
        _battery_options_sync(state);
    }
}

static void _battery_options_timer(lv_timer_t *timer)
{
    _battery_options_poll(lv_timer_get_user_data(timer));
}

static void _battery_options_close(lv_event_t *event)
{
    _battery_options_dismiss(lv_event_get_user_data(event));
}

static void _battery_options_threshold_pick(lv_event_t *event)
{
    battery_options_state_t *state = lv_event_get_user_data(event);
    const uint8_t *value = lv_obj_get_user_data(lv_event_get_target(event));
    battery_preferences_t prefs = state->prefs;
    _battery_options_dismiss(state);
    if (value != NULL)
    {
        prefs.threshold = *value;
        _battery_options_commit(state, &prefs);
    }
}

static void _battery_options_threshold_choose(lv_event_t *event)
{
    battery_options_state_t *state = lv_event_get_user_data(event);
    _battery_options_dismiss(state);
    state->sheet = app_ui_options_open(state->page.root, "开启电量", _battery_options_close, state);
    if (state->sheet == NULL)
    {
        return;
    }
    for (size_t index = 0U; index < BATTERY_OPTIONS_THRESHOLD_COUNT; ++index)
    {
        char label[12];
        (void)snprintf(label, sizeof(label), "%u%%", (unsigned)k_thresholds[index]);
        lv_obj_t *button = app_ui_sheet_add_action(state->sheet, label, false,
            _battery_options_threshold_pick, state);
        if (button != NULL)
        {
            lv_obj_set_user_data(button, (void *)&k_thresholds[index]);
            if (state->prefs.threshold == k_thresholds[index])
            {
                app_ui_button_set_kind(button, APP_UI_BUTTON_PRIMARY);
            }
        }
    }
}

static void _battery_options_confirm_cancel(lv_event_t *event)
{
    battery_options_state_t *state = lv_event_get_user_data(event);
    if (state->confirm_action == BATTERY_OPTIONS_CONFIRM_TRACK)
    {
        lv_obj_set_state(state->track_switch, LV_STATE_CHECKED, state->prefs.track_apps);
    }
    state->confirm_action = BATTERY_OPTIONS_CONFIRM_NONE;
    _battery_options_dismiss(state);
}

static void _battery_options_confirm_yes(lv_event_t *event)
{
    battery_options_state_t *state = lv_event_get_user_data(event);
    const uint8_t action = state->confirm_action;
    state->confirm_action = BATTERY_OPTIONS_CONFIRM_NONE;
    _battery_options_dismiss(state);
    if (action == BATTERY_OPTIONS_CONFIRM_TRACK)
    {
        battery_preferences_t prefs = state->prefs;
        prefs.track_apps = false;
        _battery_options_commit(state, &prefs);
    }
    else if (action == BATTERY_OPTIONS_CONFIRM_CLEAR)
    {
        if (battery_service_clear() == ESP_OK)
        {
            state->clear_pending = true;
            state->saving = true;
            app_ui_set_status_text(state->status_label, "正在清除", APP_UI_STATUS_ACCENT);
        }
        else
        {
            (void)app_ui_toast_show(state->page.root, "清除失败，请重试");
        }
    }
}

static void _battery_options_confirm_open(battery_options_state_t *state, uint8_t action,
        const char *title, const char *message)
{
    _battery_options_dismiss(state);
    state->sheet = app_ui_sheet_open(state->page.root, title, message);
    if (state->sheet == NULL)
    {
        lv_obj_set_state(state->track_switch, LV_STATE_CHECKED, state->prefs.track_apps);
        return;
    }
    state->confirm_action = action;
    (void)app_ui_sheet_add_action(state->sheet, "取消", false, _battery_options_confirm_cancel, state);
    const char *action_text = action == BATTERY_OPTIONS_CONFIRM_TRACK ? "关闭并清除" : "清除记录";
    (void)app_ui_sheet_add_action(state->sheet, action_text, true, _battery_options_confirm_yes, state);
}

static void _battery_options_switch(lv_event_t *event)
{
    battery_options_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_target_obj(event);
    battery_preferences_t prefs = state->prefs;
    if (target == state->automatic_switch)
    {
        prefs.automatic = lv_obj_has_state(target, LV_STATE_CHECKED);
    }
    else if (target == state->low_switch)
    {
        prefs.low_alert = lv_obj_has_state(target, LV_STATE_CHECKED);
    }
    else if (target == state->full_switch)
    {
        prefs.full_alert = lv_obj_has_state(target, LV_STATE_CHECKED);
    }
    else if (target == state->track_switch)
    {
        if (!lv_obj_has_state(target, LV_STATE_CHECKED))
        {
            lv_obj_set_state(target, LV_STATE_CHECKED, true);
            _battery_options_confirm_open(state, BATTERY_OPTIONS_CONFIRM_TRACK,
                                          "关闭应用时长记录", "关闭后将清除已记录的应用时长，是否继续？");
            return;
        }
        prefs.track_apps = true;
    }
    else
    {
        return;
    }
    _battery_options_commit(state, &prefs);
}

static void _battery_options_clear_choose(lv_event_t *event)
{
    _battery_options_confirm_open(lv_event_get_user_data(event), BATTERY_OPTIONS_CONFIRM_CLEAR,
                                  "清除用量记录", "将清除电量历史和应用时长，保留省电与提醒设置。");
}

static void _battery_options_mount(const app_manager_page_context_t *context)
{
    battery_options_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "省电与提醒", true);
    lv_obj_t *group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_switch(group, "自动省电", NULL, _battery_options_switch, state, &state->automatic_switch);
    state->threshold_row = app_ui_group_add_entry(group, "开启电量", &state->threshold_value,
        _battery_options_threshold_choose, state);
    state->exit_rule = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_style_text_font(state->exit_rule, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_t *support = app_ui_add_body_label(state->page.content,
        app_manager_pm_is_standby_supported() ?
        "省电时亮度最高 40%\n最多 10 秒变暗、20 秒息屏\n息屏后最多 5 秒待机\n保留“从不”设置" :
        "省电时亮度最高 40%\n最多 10 秒变暗、20 秒息屏\n保留“从不”设置");
    lv_obj_set_style_text_font(support, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_t *alerts = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_switch(alerts, "低电量提醒", "20% 和 5%", _battery_options_switch, state, &state->low_switch);
    (void)app_ui_group_add_switch(alerts, "充满提醒", NULL, _battery_options_switch, state, &state->full_switch);
    lv_obj_t *privacy = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_switch(privacy, "记录应用时长", NULL, _battery_options_switch, state, &state->track_switch);
    (void)app_ui_group_add_danger(privacy, LV_SYMBOL_TRASH, "清除用量记录", NULL, _battery_options_clear_choose, state);
    state->status_label = app_ui_add_body_label(state->page.content, " ");
    lv_obj_set_style_text_font(state->status_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    state->timer = app_ui_timer_create_passive(_battery_options_timer, 1000U, state);
    _battery_options_poll(state);
}

static void _battery_options_resume(const app_manager_page_context_t *context)
{
    battery_options_state_t *state = context->state;
    _battery_options_poll(state);
    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
    }
}

static esp_err_t _battery_options_pause(const app_manager_page_context_t *context)
{
    battery_options_state_t *state = context->state;
    state->confirm_action = BATTERY_OPTIONS_CONFIRM_NONE;
    _battery_options_dismiss(state);
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    return ESP_OK;
}

static void _battery_options_unmount(const app_manager_page_context_t *context)
{
    battery_options_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
    }
    state->timer = NULL;
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_battery_options_ops =
{
    .mount = _battery_options_mount,
    .resume = _battery_options_resume,
    .pause = _battery_options_pause,
    .unmount = _battery_options_unmount,
};

const app_manager_page_definition_t settings_battery_options_definition =
{
    .ops = &s_battery_options_ops,
    .memory_size = sizeof(battery_options_state_t),
};
