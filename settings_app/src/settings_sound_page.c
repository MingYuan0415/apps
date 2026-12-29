#define DBG_TAG "settings_sound"
#include "mt_log.h"

#include "settings_app_internal.h"

#include "audio_service.h"

typedef struct settings_sound_state
{
    app_ui_page_t page;
    lv_obj_t *entry;
    lv_obj_t *percent_label;
    lv_obj_t *meter;
    lv_obj_t *status_label;
    lv_obj_t *mute_row;
    lv_obj_t *mute_value;
    lv_obj_t *haptic_switch;
    lv_obj_t *strength_chips[3];
    lv_obj_t *sheet;
    lv_timer_t *poll_timer;
    uint8_t haptic_strength;
    bool muted;
} settings_sound_state_t;

_Static_assert(sizeof(settings_sound_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Sound page state exceeds the lifecycle arena slot");

static void _haptics_sync(settings_sound_state_t *state)
{
    bool enabled;
    if (!state->haptic_switch ||
            app_manager_haptics_get(&enabled, &state->haptic_strength) != ESP_OK)
    {
        return;
    }
    lv_obj_set_state(state->haptic_switch, LV_STATE_CHECKED, enabled);
    for (uint8_t i = 0U; i < 3U; i++)
    {
        lv_obj_t *chip = state->strength_chips[i];
        app_ui_chip_set_selected(chip, state->haptic_strength == i + 1U);
        lv_obj_set_state(chip, LV_STATE_DISABLED, !enabled);
    }
}

static void _sound_haptic_set(settings_sound_state_t *state, bool enabled, uint8_t strength)
{
    if (app_manager_haptics_set(enabled, strength) != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "设置触感失败，请重试");
    }
    _haptics_sync(state);
}

static void _sound_haptic_switch(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    const bool enabled = lv_obj_has_state(state->haptic_switch, LV_STATE_CHECKED);
    _sound_haptic_set(state, enabled, state->haptic_strength);
}

static void _sound_haptic_chip(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    if (!lv_obj_has_state(state->haptic_switch, LV_STATE_CHECKED))
    {
        return;
    }
    lv_obj_t *target = lv_event_get_current_target(event);
    for (uint8_t i = 0U; i < 3U; i++)
    {
        if (state->strength_chips[i] == target)
        {
            _sound_haptic_set(state, true, i + 1U);
            return;
        }
    }
}

static void _sound_sync(settings_sound_state_t *state)
{
    uint8_t percent = 0U;
    bool muted = false;
    const bool available = audio_service_get_volume(&percent) == ESP_OK && percent <= 100U;
    const bool can_mute = available && audio_service_get_mute(&muted) == ESP_OK;
    lv_obj_set_state(state->entry, LV_STATE_DISABLED, !available);
    lv_obj_set_hidden(state->meter, !available);
    settings_ui_meter_set(state->meter, percent);
    lv_obj_set_state(state->mute_row, LV_STATE_DISABLED, !can_mute);
    char text[8];
    (void)snprintf(text, sizeof(text), "%u%%", (unsigned)percent);
    app_ui_label_set_text_if(state->percent_label, available ? text : "--");
    app_ui_label_set_text_if(state->mute_value, !can_mute ? "不可用" : muted ? "已静音" : "关闭");
    const char *status = !available ? "音频不可用" :
                         !can_mute ? "静音不可用" :
                         muted ? "取消静音后恢复当前音量" : "";
    app_ui_label_set_text_if(state->status_label, status);
    if (state->haptic_switch)
    {
        lv_obj_set_hidden(state->status_label, status[0] == '\0');
    }
}

static void _sound_close(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _sound_confirm(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    _sound_close(event);
    bool muted = false;
    if (audio_service_get_mute(&muted) != ESP_OK ||
            (muted == state->muted && audio_service_set_mute(!muted) != ESP_OK))
    {
        (void)app_ui_toast_show(state->page.root, "切换静音失败，请重试");
    }
    _sound_sync(state);
}

static void _sound_mute(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    if (audio_service_get_mute(&state->muted) != ESP_OK)
    {
        _sound_sync(state);
        return;
    }
    state->sheet = app_ui_options_open(state->page.root, "扬声器静音", _sound_close, state);
    (void)app_ui_sheet_add_action(state->sheet, state->muted ? "取消静音" : "开启静音",
                                  false, _sound_confirm, state);
}

static void _sound_poll(lv_timer_t *timer)
{
    _sound_sync(lv_timer_get_user_data(timer));
}

static void _sound_mount(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    const bool haptics = app_manager_haptics_get(NULL, NULL) == ESP_OK;
    app_ui_page_create_task(&state->page, haptics ? "声音与触感" : "声音", APP_UI_PAGE_OVERVIEW);
    state->entry = settings_ui_add_level_entry(state->page.content, APP_MANAGER_LEVEL_VOLUME,
        &state->percent_label, &state->meter);
    lv_obj_t *group = app_ui_group_create(state->page.content);
    state->mute_row = app_ui_group_add_entry(group, "扬声器静音", &state->mute_value,
        _sound_mute, state);
    state->status_label = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_style_text_font(state->status_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    if (haptics)
    {
        lv_obj_t *feedback = app_ui_group_create(state->page.content);
        lv_obj_t *switch_row = app_ui_group_add_switch(feedback, "触感反馈", NULL,
            _sound_haptic_switch, state, &state->haptic_switch);
        lv_obj_set_user_flag(switch_row, APP_MANAGER_USER_FLAG_HAPTIC_CUSTOM, true);
        lv_obj_set_user_flag(state->haptic_switch, APP_MANAGER_USER_FLAG_HAPTIC_CUSTOM, true);
        app_ui_add_section(state->page.content, "触感强度");
        lv_obj_t *chips = app_ui_chip_row_create(state->page.content);
        static const char *const labels[] = {"轻", "中", "强"};
        for (uint8_t i = 0U; i < 3U; i++)
        {
            state->strength_chips[i] = app_ui_chip_create(chips, labels[i],
                _sound_haptic_chip, state);
            lv_obj_set_style_opa(state->strength_chips[i], LV_OPA_40, LV_STATE_DISABLED);
            lv_obj_set_user_flag(state->strength_chips[i], APP_MANAGER_USER_FLAG_HAPTIC_CUSTOM, true);
        }
    }
    state->poll_timer = app_ui_timer_create_passive(_sound_poll, 250U, state);
}

static void _sound_resume(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    _sound_sync(state);
    _haptics_sync(state);
    if (state->poll_timer != NULL)
    {
        lv_timer_resume(state->poll_timer);
    }
}

static esp_err_t _sound_pause(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    return ESP_OK;
}

static void _sound_unmount(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    if (state->poll_timer != NULL)
    {
        lv_timer_delete(state->poll_timer);
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_settings_sound_ops =
{
    .mount = _sound_mount,
    .resume = _sound_resume,
    .pause = _sound_pause,
    .unmount = _sound_unmount,
};

const app_manager_page_definition_t settings_sound_page_definition =
{
    .ops = &s_settings_sound_ops,
    .memory_size = sizeof(settings_sound_state_t),
};
