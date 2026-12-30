#define DBG_TAG "settings_display"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "battery_service.h"

#define SETTINGS_SCREEN_CHIP_COUNT 4U
#define SETTINGS_STANDBY_CHIP_COUNT 3U
/* -1 is a legal "never" value, so persistence tracking needs its own
 * sentinel. */
#define SETTINGS_PM_PENDING_NONE (-2)
#define SETTINGS_PM_PENDING_TICKS 6U

typedef struct settings_display_chip
{
    int32_t timeout_ms;
    bool standby;
} settings_display_chip_t;

typedef struct settings_display_state
{
    app_ui_page_t page;
    lv_obj_t *percent_label;
    lv_obj_t *meter;
    lv_obj_t *battery_hint_label;
    lv_obj_t *status_label;
    lv_obj_t *screen_value;
    lv_obj_t *standby_value;
    lv_obj_t *standby_row;
    lv_obj_t *motion_raise_switch;
    lv_obj_t *motion_flip_switch;
    lv_obj_t *sheet;
    lv_timer_t *pending_timer;
    int32_t pending_screen_ms;
    int32_t pending_standby_ms;
    uint8_t pending_ticks;
    settings_display_chip_t chip_ctx[SETTINGS_SCREEN_CHIP_COUNT];
} settings_display_state_t;

_Static_assert(sizeof(settings_display_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Display page state exceeds the lifecycle arena slot");

static const int32_t k_screen_ms[SETTINGS_SCREEN_CHIP_COUNT] = {30000, 60000,
                                                                300000, -1
                                                               };
static const char *const k_screen_text[SETTINGS_SCREEN_CHIP_COUNT] =
{"30 秒", "1 分钟", "5 分钟", "从不"};
static const int32_t k_standby_ms[SETTINGS_STANDBY_CHIP_COUNT] = {5000, 30000,
                                                                  -1
                                                                 };
static const char *const k_standby_text[SETTINGS_STANDBY_CHIP_COUNT] =
{"5 秒", "30 秒", "从不"};

static void _display_sync_brightness(settings_display_state_t *state)
{
    char text[128];
    const uint8_t percent = app_manager_screen_brightness_percent(app_manager_screen_get_brightness());
    const bool saving = battery_service_saving();
    const bool limited = saving && percent > APP_MANAGER_SAVER_BRIGHTNESS_PERCENT;
    settings_ui_meter_set(state->meter, percent);
    (void)snprintf(text, sizeof(text), "%s%u%%", limited ? "已设 " : "", (unsigned)percent);
    app_ui_label_set_text_if(state->percent_label, text);
    if (state->battery_hint_label != NULL)
    {
        lv_obj_set_hidden(state->battery_hint_label, !saving);
        if (saving)
        {
            const int32_t screen = app_manager_pm_get_timeout_ms();
            const bool off = screen > APP_MANAGER_SAVER_OFF_MS;
            const bool standby = screen >= 0 && app_manager_pm_is_standby_supported() &&
                                 app_manager_pm_get_standby_delay_ms() > APP_MANAGER_SAVER_STANDBY_MS;
            const char *timers = off && standby ? "\n20 秒后熄屏，熄屏 5 秒后待机" :
                                 off ? "\n自动熄屏缩短至 20 秒" :
                                 standby ? "\n熄屏 5 秒后待机" : "";
            (void)snprintf(text, sizeof(text), "省电中 · %s %u%%%s",
                           limited ? "当前亮度" : "亮度最高", APP_MANAGER_SAVER_BRIGHTNESS_PERCENT, timers);
            app_ui_label_set_text_if(state->battery_hint_label, text);
        }
    }
}

static const char *_display_timeout_text(int32_t ms, const int32_t *values,
        const char *const *labels, size_t count)
{
    for (size_t index = 0; index < count; ++index)
    {
        if (ms == values[index])
        {
            return labels[index];
        }
    }
    return "自定义";
}

static void _display_sync_motion(settings_display_state_t *state)
{
    bool raise = false;
    bool flip = false;
    if (state->motion_raise_switch == NULL ||
            app_manager_motion_get(&raise, &flip) != ESP_OK)
    {
        return;
    }
    lv_obj_set_state(state->motion_raise_switch, LV_STATE_CHECKED, raise);
    lv_obj_set_state(state->motion_flip_switch, LV_STATE_CHECKED, flip);
}

static void _display_motion_switch(lv_event_t *event)
{
    settings_display_state_t *state = lv_event_get_user_data(event);
    const bool raise = lv_obj_has_state(state->motion_raise_switch, LV_STATE_CHECKED);
    const bool flip = lv_obj_has_state(state->motion_flip_switch, LV_STATE_CHECKED);
    if (app_manager_motion_set(raise, flip) != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "设置失败，请重试");
    }
    _display_sync_motion(state);
}

static void _display_sync(settings_display_state_t *state)
{
    _display_sync_brightness(state);
    const int32_t screen = state->pending_screen_ms != SETTINGS_PM_PENDING_NONE ?
                           state->pending_screen_ms : app_manager_pm_get_timeout_ms();
    app_ui_label_set_text_if(state->screen_value, _display_timeout_text(screen,
            k_screen_ms, k_screen_text, SETTINGS_SCREEN_CHIP_COUNT));
    if (state->standby_row != NULL)
    {
        lv_obj_set_hidden(state->standby_row, screen == -1);
        const int32_t delay = state->pending_standby_ms != SETTINGS_PM_PENDING_NONE ?
                              state->pending_standby_ms : app_manager_pm_get_standby_delay_ms();
        app_ui_label_set_text_if(state->standby_value, _display_timeout_text(delay,
                k_standby_ms, k_standby_text, SETTINGS_STANDBY_CHIP_COUNT));
    }
    _display_sync_motion(state);
}

static void _display_dismiss(settings_display_state_t *state)
{
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _display_close(lv_event_t *event)
{
    _display_dismiss(lv_event_get_user_data(event));
}

static void _display_forget_pending(settings_display_state_t *state)
{
    state->pending_screen_ms = SETTINGS_PM_PENDING_NONE;
    state->pending_standby_ms = SETTINGS_PM_PENDING_NONE;
}

static void _display_pending_timer(lv_timer_t *timer)
{
    settings_display_state_t *state = lv_timer_get_user_data(timer);
    if (state->pending_screen_ms == SETTINGS_PM_PENDING_NONE &&
            state->pending_standby_ms == SETTINGS_PM_PENDING_NONE)
    {
        _display_sync_brightness(state);
        return;
    }
    if (state->pending_screen_ms != SETTINGS_PM_PENDING_NONE &&
            app_manager_pm_get_timeout_ms() == state->pending_screen_ms)
    {
        state->pending_screen_ms = SETTINGS_PM_PENDING_NONE;
    }
    if (state->pending_standby_ms != SETTINGS_PM_PENDING_NONE &&
            app_manager_pm_get_standby_delay_ms() == state->pending_standby_ms)
    {
        state->pending_standby_ms = SETTINGS_PM_PENDING_NONE;
    }
    if (state->pending_screen_ms == SETTINGS_PM_PENDING_NONE &&
            state->pending_standby_ms == SETTINGS_PM_PENDING_NONE)
    {
        app_ui_set_status_text(state->status_label, "已保存", APP_UI_STATUS_SUCCESS);
        _display_sync(state);
        return;
    }
    if (++state->pending_ticks > SETTINGS_PM_PENDING_TICKS)
    {
        _display_forget_pending(state);
        app_ui_set_status_text(state->status_label, "保存失败",
                               APP_UI_STATUS_ERROR);
        LOG_W("pm timeout persist not observed");
        _display_sync(state);
        return;
    }
    _display_sync(state);
}

static void _display_chip_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_display_state_t *state = lv_event_get_user_data(event);
    const settings_display_chip_t *chip =
        lv_obj_get_user_data(lv_event_get_target(event));
    if (state == NULL || chip == NULL)
    {
        return;
    }
    _display_dismiss(state);
    /* Persistence runs on the app-control task; the pending timer watches
     * the getter for the adopted value instead of blocking the UI worker. */
    const esp_err_t result = chip->standby ?
                             app_manager_pm_set_standby_delay_ms_async(
                                 chip->timeout_ms) :
                             app_manager_pm_set_timeout_ms_async(
                                 chip->timeout_ms);
    if (result != ESP_OK)
    {
        app_ui_set_status_text(state->status_label, "保存失败",
                               APP_UI_STATUS_ERROR);
        LOG_W("timeout update failed: %s", esp_err_to_name(result));
        return;
    }
    if (chip->standby)
    {
        state->pending_standby_ms = chip->timeout_ms;
    }
    else
    {
        state->pending_screen_ms = chip->timeout_ms;
    }
    state->pending_ticks = 0U;
    app_ui_set_status_text(state->status_label, "正在保存",
                           APP_UI_STATUS_ACCENT);
    _display_sync(state);
}

static void _display_choose(lv_event_t *event)
{
    settings_display_state_t *state = lv_event_get_user_data(event);
    const bool standby = lv_event_get_current_target(event) == state->standby_row;
    const size_t count = standby ? SETTINGS_STANDBY_CHIP_COUNT : SETTINGS_SCREEN_CHIP_COUNT;
    const int32_t *values = standby ? k_standby_ms : k_screen_ms;
    const char *const *labels = standby ? k_standby_text : k_screen_text;
    const char *current = lv_label_get_text(standby ? state->standby_value : state->screen_value);
    state->sheet = app_ui_options_open(state->page.root, standby ? "熄屏后待机" : "自动熄屏", _display_close, state);
    if (state->sheet == NULL)
    {
        return;
    }
    for (size_t index = 0U; index < count; ++index)
    {
        settings_display_chip_t *ctx = &state->chip_ctx[index];
        ctx->timeout_ms = values[index];
        ctx->standby = standby;
        lv_obj_t *button = app_ui_sheet_add_action(state->sheet, labels[index], false,
            _display_chip_event, state);
        if (button != NULL)
        {
            lv_obj_set_user_data(button, ctx);
            if (strcmp(current, labels[index]) == 0)
            {
                app_ui_button_set_kind(button, APP_UI_BUTTON_PRIMARY);
                lv_obj_t *check = app_ui_image(button, APP_IMAGE_UI_CHECK, LV_SYMBOL_OK, 24);
                app_ui_icon_set_color(check, APP_UI_COLOR_ON_ACCENT);
                lv_obj_align(check, LV_ALIGN_RIGHT_MID, -12, 0);
            }
        }
    }
}

static void _display_mount(const app_manager_page_context_t *context)
{
    settings_display_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    _display_forget_pending(state);
    app_ui_page_create_task(&state->page, "显示与电源", APP_UI_PAGE_OVERVIEW);
    (void)settings_ui_add_level_entry(state->page.content, APP_MANAGER_LEVEL_BRIGHTNESS,
                                      &state->percent_label, &state->meter);
    state->battery_hint_label = app_ui_add_body_label(state->page.content, " ");
    lv_obj_set_style_text_font(state->battery_hint_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_align(state->battery_hint_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(state->battery_hint_label, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_obj_set_hidden(state->battery_hint_label, true);
    lv_obj_t *group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_entry(group, "自动熄屏", &state->screen_value, _display_choose, state);
    if (app_manager_pm_is_standby_supported())
    {
        state->standby_row = app_ui_group_add_entry(group, "熄屏后待机", &state->standby_value,
            _display_choose, state);
    }
    if (app_manager_motion_get(NULL, NULL) == ESP_OK)
    {
        (void)app_ui_group_add_switch(group, "抬腕亮屏", NULL,
                                      _display_motion_switch, state, &state->motion_raise_switch);
        (void)app_ui_group_add_switch(group, "翻转熄屏", NULL,
                                      _display_motion_switch, state, &state->motion_flip_switch);
    }

    state->status_label = app_ui_add_body_label(state->page.content, " ");
    lv_obj_set_style_text_font(state->status_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_align(state->status_label, LV_TEXT_ALIGN_CENTER, 0);
    state->pending_timer = app_ui_timer_create_passive(_display_pending_timer, 500U, state);

    _display_sync(state);
}

static void _display_resume(const app_manager_page_context_t *context)
{
    settings_display_state_t *state = context->state;
    _display_forget_pending(state);
    _display_sync(state);
    if (state->pending_timer != NULL)
    {
        lv_timer_resume(state->pending_timer);
    }
}

static esp_err_t _display_pause(const app_manager_page_context_t *context)
{
    settings_display_state_t *state = context->state;
    _display_dismiss(state);
    _display_forget_pending(state);
    if (state->pending_timer != NULL)
    {
        lv_timer_pause(state->pending_timer);
    }
    return ESP_OK;
}

static void _display_unmount(const app_manager_page_context_t *context)
{
    settings_display_state_t *state = context->state;
    if (state->pending_timer != NULL)
    {
        lv_timer_delete(state->pending_timer);
        state->pending_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_settings_display_ops =
{
    .mount = _display_mount,
    .resume = _display_resume,
    .pause = _display_pause,
    .unmount = _display_unmount,
};

const app_manager_page_definition_t settings_display_page_definition =
{
    .ops = &s_settings_display_ops,
    .memory_size = sizeof(settings_display_state_t),
};
