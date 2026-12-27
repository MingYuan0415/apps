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
    lv_obj_t *sheet;
    lv_timer_t *poll_timer;
    bool muted;
} settings_sound_state_t;

_Static_assert(sizeof(settings_sound_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Sound page state exceeds the lifecycle arena slot");

static void _sound_enable(lv_obj_t *control, bool enabled)
{
    if (enabled)
    {
        lv_obj_remove_state(control, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_add_state(control, LV_STATE_DISABLED);
    }
}

static void _sound_sync(settings_sound_state_t *state)
{
    uint8_t percent = 0U;
    bool muted = false;
    const bool available = audio_service_get_volume(&percent) == ESP_OK && percent <= 100U;
    const bool can_mute = available && audio_service_get_mute(&muted) == ESP_OK;
    _sound_enable(state->entry, available);
    lv_obj_set_hidden(state->meter, !available);
    settings_ui_meter_set(state->meter, percent);
    _sound_enable(state->mute_row, can_mute);
    char text[8];
    (void)snprintf(text, sizeof(text), "%u%%", (unsigned)percent);
    app_ui_label_set_text_if(state->percent_label, available ? text : "--");
    app_ui_label_set_text_if(state->mute_value, !can_mute ? "不可用" : muted ? "已静音" : "关闭");
    app_ui_label_set_text_if(state->status_label, !available ? "音频不可用" :
                             !can_mute ? "静音不可用" : muted ? "取消静音后恢复当前音量" : "");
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
    app_ui_page_create_task(&state->page, "声音", APP_UI_PAGE_OVERVIEW);
    state->entry = settings_ui_add_level_entry(state->page.content, APP_MANAGER_LEVEL_VOLUME,
        &state->percent_label, &state->meter);
    lv_obj_t *group = app_ui_group_create(state->page.content);
    state->mute_row = app_ui_group_add_entry(group, "扬声器静音", &state->mute_value,
        _sound_mute, state);
    state->status_label = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_style_text_font(state->status_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    state->poll_timer = app_ui_timer_create_passive(_sound_poll, 250U, state);
}

static void _sound_resume(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    _sound_sync(state);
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
