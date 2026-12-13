#define DBG_TAG "settings_sound"
#include "mt_log.h"

#include "settings_app_internal.h"

#include "audio_service.h"

typedef struct settings_sound_state
{
    app_ui_page_t page;
    lv_obj_t *slider;
    lv_obj_t *percent_label;
    lv_obj_t *status_label;
    lv_obj_t *mute_row;
    lv_obj_t *mute_switch;
    lv_obj_t *down;
    lv_obj_t *up;
    lv_timer_t *poll_timer;
    uint8_t committed_volume;
    bool dragging;
    bool restoring;
} settings_sound_state_t;

_Static_assert(sizeof(settings_sound_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Sound page state exceeds the lifecycle arena slot");

static void _sound_percent_text(settings_sound_state_t *state,
                                uint8_t percent)
{
    lv_label_set_text_fmt(state->percent_label, "%u%%", (unsigned)percent);
}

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

/* The row mirrors the service: a level it cannot read means the board has no
 * audio path, so the control is greyed instead of pretending to work. */
static void _sound_sync(settings_sound_state_t *state, bool force)
{
    uint8_t percent = 0U;
    bool muted = false;
    const bool available = audio_service_get_volume(&percent) == ESP_OK && percent <= 100U;
    const bool can_mute = available && audio_service_get_mute(&muted) == ESP_OK;
    if (!force && available != lv_obj_has_state(state->slider, LV_STATE_DISABLED) &&
            can_mute != lv_obj_has_state(state->mute_switch, LV_STATE_DISABLED) &&
            muted == lv_obj_has_state(state->mute_switch, LV_STATE_CHECKED) &&
            (!available || percent == state->committed_volume))
    {
        return;
    }
    _sound_enable(state->slider, available);
    _sound_enable(state->down, available);
    _sound_enable(state->up, available);
    _sound_enable(state->mute_switch, can_mute);
    _sound_enable(state->mute_row, can_mute);
    if (muted)
    {
        lv_obj_add_state(state->mute_switch, LV_STATE_CHECKED);
    }
    else
    {
        lv_obj_remove_state(state->mute_switch, LV_STATE_CHECKED);
    }
    if (!available)
    {
        lv_slider_set_value(state->slider, 0, LV_ANIM_OFF);
        lv_label_set_text(state->percent_label, "--");
        app_ui_set_status_text(state->status_label, "音频不可用",
                               APP_UI_STATUS_WARNING);
        return;
    }
    state->committed_volume = percent;
    lv_slider_set_value(state->slider, (int32_t)percent, LV_ANIM_OFF);
    _sound_percent_text(state, percent);

    app_ui_set_status_text(state->status_label, !can_mute ? "静音不可用" :
                           muted ? "已静音" : " ",
                           muted || !can_mute ? APP_UI_STATUS_WARNING : APP_UI_STATUS_NEUTRAL);
}

static void _sound_mute_event(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    const bool mute = lv_obj_has_state(state->mute_switch, LV_STATE_CHECKED);
    const esp_err_t result = audio_service_set_mute(mute);
    _sound_sync(state, true);
    if (result != ESP_OK)
    {
        app_ui_set_status_text(state->status_label, "切换静音失败", APP_UI_STATUS_ERROR);
    }
}

static void _sound_commit(settings_sound_state_t *state, uint8_t percent)
{
    const esp_err_t result = audio_service_set_volume_persisted(percent);
    _sound_sync(state, true);
    if (result != ESP_OK)
    {
        app_ui_set_status_text(state->status_label, "保存失败", APP_UI_STATUS_ERROR);
    }
    else
    {
        app_ui_set_status_text(state->status_label,
                               lv_obj_has_state(state->mute_switch, LV_STATE_CHECKED) ?
                               "已保存 · 静音中" : "已保存", APP_UI_STATUS_SUCCESS);
    }
}

static void _sound_step_event(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    uint8_t value = 0U;
    if (audio_service_get_volume(&value) != ESP_OK || value > 100U)
    {
        _sound_sync(state, true);
        return;
    }
    const int32_t next = value + (lv_event_get_current_target(event) == state->up ? 5 : -5);
    const uint8_t percent = next > 100 ? 100 : next < 0 ? 0 : (uint8_t)next;
    if (value != percent)
    {
        _sound_commit(state, percent);
    }
    else
    {
        _sound_sync(state, false);
    }
}

static void _sound_event(lv_event_t *event)
{
    settings_sound_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->slider == NULL)
    {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_VALUE_CHANGED && state->restoring)
    {
        return;
    }
    const uint8_t percent = (uint8_t)lv_slider_get_value(state->slider);

    if (code == LV_EVENT_PRESS_LOST)
    {
        state->dragging = false;
        const esp_err_t result =
            audio_service_set_volume(state->committed_volume);
        state->restoring = true;
        lv_slider_set_value(state->slider, state->committed_volume,
                            LV_ANIM_OFF);
        state->restoring = false;
        _sound_percent_text(state, state->committed_volume);
        app_ui_set_status_text(state->status_label,
                               result == ESP_OK ? "已取消" : "取消失败",
                               result == ESP_OK ? APP_UI_STATUS_NEUTRAL :
                               APP_UI_STATUS_WARNING);
        return;
    }

    _sound_percent_text(state, percent);
    if (code == LV_EVENT_VALUE_CHANGED)
    {
        state->dragging = true;
        /* Preview only: set_volume never touches flash, so the drag stays
         * cheap and the codec is the single side effect. */
        const esp_err_t result = audio_service_set_volume(percent);
        app_ui_set_status_text(state->status_label,
                               result == ESP_OK ? "正在应用" : "应用失败",
                               result == ESP_OK ? APP_UI_STATUS_ACCENT :
                               APP_UI_STATUS_WARNING);
    }
    else if (code == LV_EVENT_RELEASED)
    {
        state->dragging = false;
        _sound_commit(state, percent);
    }
}

static void _sound_poll(lv_timer_t *timer)
{
    settings_sound_state_t *state = lv_timer_get_user_data(timer);
    if (!state->dragging && !app_manager_control_center_is_visible())
    {
        _sound_sync(state, false);
    }
}

static void _sound_mount(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "声音", true);
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_NONE);
    lv_obj_set_scrollable(state->page.content, false);
    lv_obj_set_style_pad_bottom(state->page.content, APP_UI_PAGE_MARGIN, 0);

    lv_obj_t *level = settings_ui_add_level_row(state->page.content, "音量",
        APP_IMAGE_UI_VOLUME,
        LV_SYMBOL_VOLUME_MAX,
        APP_UI_COLOR_RAIN,
        0, 100, 0,
        _sound_event, state,
        &state->slider,
        &state->percent_label);

    lv_obj_t *steps = app_ui_button_row_create(level, APP_UI_CHIP_HEIGHT);
    state->down = app_ui_button_create(steps, "-5%", _sound_step_event, state);
    state->up = app_ui_button_create(steps, "+5%", _sound_step_event, state);
    lv_obj_t *output_group = app_ui_group_create(state->page.content);
    state->mute_row = app_ui_group_add_switch(output_group, "扬声器静音", NULL,
        _sound_mute_event, state, &state->mute_switch);
    state->status_label = app_ui_add_body_label(state->page.content, " ");
    lv_obj_set_style_text_font(state->status_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_align(state->status_label, LV_TEXT_ALIGN_CENTER, 0);

    state->poll_timer = app_ui_timer_create_passive(_sound_poll, 500U, state);
    _sound_sync(state, true);
}

static void _sound_resume(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    _sound_sync(state, true);
    if (state->poll_timer != NULL)
    {
        lv_timer_resume(state->poll_timer);
    }
}

static esp_err_t _sound_pause(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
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
