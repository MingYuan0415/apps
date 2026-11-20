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
    lv_obj_t *output_pill;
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

/* The row mirrors the service: a level it cannot read means the board has no
 * audio path, so the control is greyed instead of pretending to work. */
static void _sound_sync(settings_sound_state_t *state)
{
    uint8_t percent = 0U;
    if (audio_service_get_volume(&percent) != ESP_OK)
    {
        lv_obj_add_state(state->slider, LV_STATE_DISABLED);
        lv_label_set_text(state->percent_label, "--");
        app_ui_set_status_text(state->status_label, "音频不可用",
                               APP_UI_STATUS_WARNING);
        app_ui_pill_set(state->output_pill, "不可用", APP_UI_STATUS_ERROR);
        return;
    }
    lv_obj_remove_state(state->slider, LV_STATE_DISABLED);
    if (percent > 100U)
    {
        percent = 100U;
    }
    if (!state->dragging)
    {
        state->committed_volume = percent;
    }
    lv_slider_set_value(state->slider, (int32_t)percent, LV_ANIM_OFF);
    _sound_percent_text(state, percent);

    bool muted = false;
    if (audio_service_get_mute(&muted) == ESP_OK && muted)
    {
        app_ui_set_status_text(state->status_label, "已静音",
                               APP_UI_STATUS_WARNING);
        app_ui_pill_set(state->output_pill, "静音", APP_UI_STATUS_WARNING);
    }
    else
    {
        app_ui_set_status_text(state->status_label, "拖动即时生效,松手保存",
                               APP_UI_STATUS_NEUTRAL);
        app_ui_pill_set(state->output_pill, "扬声器", APP_UI_STATUS_SUCCESS);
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
        /* The settled level is applied now; audio_service queues the one-byte
         * NVS commit on a flash-safe worker. */
        const esp_err_t result =
            audio_service_set_volume_persisted(percent);
        if (result == ESP_OK)
        {
            state->committed_volume = percent;
        }
        app_ui_set_status_text(state->status_label,
                               result == ESP_OK ? "已保存" : "保存失败",
                               result == ESP_OK ? APP_UI_STATUS_SUCCESS :
                               APP_UI_STATUS_ERROR);
    }
}

static void _sound_mount(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "声音", true);
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_NONE);
    lv_obj_set_scrollable(state->page.content, false);
    lv_obj_set_style_pad_top(state->page.content, 0, 0);
    lv_obj_set_style_pad_bottom(state->page.content, 0, 0);

    lv_obj_t *volume_section = app_ui_add_section(state->page.content, "音量");
    lv_obj_set_style_pad_top(volume_section, 0, 0);
    (void)settings_ui_add_level_row(state->page.content,
                                    APP_IMAGE_UI_VOLUME,
                                    LV_SYMBOL_VOLUME_MAX,
                                    APP_UI_COLOR_RAIN,
                                    0, 100, 0,
                                    _sound_event, state,
                                    &state->slider,
                                    &state->percent_label);

    state->status_label = app_ui_add_body_label(state->page.content, " ");
    lv_obj_set_width(state->status_label, LV_PCT(100));
    lv_obj_set_style_text_font(state->status_label,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->status_label,
                                lv_color_hex(APP_UI_COLOR_FAINT), 0);

    lv_obj_t *output_group = app_ui_group_create(state->page.content);
    (void)settings_ui_add_status_index_row(output_group, APP_IMAGE_UI_VOLUME,
                                           LV_SYMBOL_VOLUME_MAX, "输出",
                                           &state->output_pill,
                                           APP_UI_STATUS_SUCCESS, NULL, NULL);

    _sound_sync(state);
}

static void _sound_resume(const app_manager_page_context_t *context)
{
    _sound_sync(context->state);
}

static void _sound_unmount(const app_manager_page_context_t *context)
{
    settings_sound_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
    state->slider = NULL;
    state->percent_label = NULL;
    state->status_label = NULL;
    state->output_pill = NULL;
}

static const app_manager_page_ops_t s_settings_sound_ops =
{
    .mount = _sound_mount,
    .resume = _sound_resume,
    .unmount = _sound_unmount,
};

const app_manager_page_definition_t settings_sound_page_definition =
{
    .ops = &s_settings_sound_ops,
    .memory_size = sizeof(settings_sound_state_t),
};
