#include "settings_battery_chart.h"

typedef struct battery_page
{
    app_ui_page_t page;
    settings_battery_chart_t chart;
    lv_obj_t *level;
    lv_obj_t *state;
    lv_obj_t *meter;
    lv_obj_t *toggle;
    lv_obj_t *summary;
    lv_obj_t *options;
    lv_timer_t *timer;
    uint32_t chart_ms;
} battery_page_t;

_Static_assert(sizeof(battery_page_t) <= APP_MANAGER_PAGE_STATE_BYTES, "Battery page state exceeds slot");

static const char *_battery_supply(const power_info_t *info)
{
    if (info->is_charging)
    {
        return "充电中";
    }
    if (info->is_discharging)
    {
        return "电池供电";
    }
    if (info->battery_full)
    {
        return "已充满";
    }
    return info->is_vbus_connected ? "外部供电" : "未充电";
}

static void _battery_update_readout(battery_page_t *state)
{
    power_service_snapshot_t sample = {0};
    power_gauge_snapshot_t gauge = {0};
    const bool valid = power_service_get_snapshot(&sample) == ESP_OK && sample.valid;
    const int percent = valid ? sample.info.battery_percent : -1;
    const bool charging = valid && sample.info.is_charging;
    const uint32_t color = percent < 0 ? APP_UI_COLOR_MUTED :
                           charging || sample.info.battery_full ? APP_UI_COLOR_SUCCESS :
                           percent <= 5 ? APP_UI_COLOR_WARNING :
                           percent <= 20 ? APP_UI_COLOR_SUN : APP_UI_COLOR_SUCCESS;
    char level[12] = "--";
    char status[96];
    if (percent >= 0)
    {
        snprintf(level, sizeof(level), "%d%%", percent);
        (void)power_service_get_gauge(&gauge);
        const unsigned minutes = power_service_estimate_minutes(&sample, &gauge);
        if (gauge.profile_mismatch)
        {
            snprintf(status, sizeof(status), "%s · 电量仅供参考", _battery_supply(&sample.info));
        }
        else if (minutes)
        {
            const char *prefix = charging ? "约" : "电池供电 · 约";
            const char *suffix = charging ? "充满" : "";
            if (minutes >= 1440)
            {
                snprintf(status, sizeof(status), "%s%u天%u小时%s", prefix, minutes / 1440,
                         minutes / 60 % 24, suffix);
            }
            else if (minutes >= 60)
            {
                snprintf(status, sizeof(status), "%s%u小时%u分%s", prefix, minutes / 60, minutes % 60, suffix);
            }
            else
            {
                snprintf(status, sizeof(status), "%s%u分钟%s", prefix, minutes, suffix);
            }
        }
        else
        {
            snprintf(status, sizeof(status), "%s", _battery_supply(&sample.info));
        }
    }
    else
    {
        snprintf(status, sizeof(status), "%s", valid ? "未检测到电池" : "电量暂不可用");
    }
    app_ui_label_set_text_if(state->level, level);
    app_ui_label_set_text_if(state->state, status);
    lv_obj_set_style_bg_color(state->meter, lv_color_hex(color), LV_PART_INDICATOR);
    settings_ui_meter_set(state->meter, percent);
}

static void _battery_render(battery_page_t *state, bool refresh_chart)
{
    _battery_update_readout(state);
    battery_status_t status = {0};
    const bool valid = battery_service_status(&status) == ESP_OK;
    lv_obj_set_state(state->toggle, LV_STATE_CHECKED, status.saving);
    lv_obj_set_state(state->toggle, LV_STATE_DISABLED, !valid);
    lv_obj_set_state(state->options, LV_STATE_DISABLED, !valid);
    char text[64];
    if (!valid || status.save_failed || status.history_unavailable)
    {
        snprintf(text, sizeof(text), "%s", valid ? "待重试" : "暂不可用");
    }
    else if (status.automatic)
    {
        snprintf(text, sizeof(text), "自动开启");
    }
    else if (status.saving)
    {
        snprintf(text, sizeof(text), "手动开启");
    }
    else if (status.suppressed && status.prefs.automatic)
    {
        snprintf(text, sizeof(text), "本次暂停");
    }
    else if (status.prefs.automatic)
    {
        snprintf(text, sizeof(text), "自动 %u%%", (unsigned)status.prefs.threshold);
    }
    else
    {
        snprintf(text, sizeof(text), "自动已关");
    }
    app_ui_label_set_text_if(state->summary, text);
    if (refresh_chart || lv_tick_elaps(state->chart_ms) >= 30000U)
    {
        (void)settings_battery_chart_refresh(&state->chart);
        state->chart_ms = lv_tick_get();
    }
}

static void _battery_toggle(lv_event_t *event)
{
    battery_page_t *state = lv_event_get_user_data(event);
    battery_status_t status;
    if (battery_service_status(&status) == ESP_OK)
    {
        status.prefs.manual = lv_obj_has_state(state->toggle, LV_STATE_CHECKED);
        if (battery_service_configure(&status.prefs, !status.prefs.manual) != ESP_OK)
        {
            (void)app_ui_toast_show(state->page.root, "设置失败，请重试");
        }
    }
    _battery_render(state, false);
}

static void _battery_timer(lv_timer_t *timer)
{
    _battery_render(lv_timer_get_user_data(timer), false);
}

static void _battery_mount(const app_manager_page_context_t *context)
{
    battery_page_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "电池", true);
    lv_obj_t *content = state->page.content;
    lv_obj_t *hero = settings_battery_card(content, 120, settings_ui_open_page_event,
                                           (void *)SETTINGS_PAGE_BATTERY_DATA);
    state->level = settings_battery_label(hero, "--", APP_THEME_FONT_HUGE, APP_UI_COLOR_TEXT);
    lv_obj_align(state->level, LV_ALIGN_TOP_LEFT, 0, 2);
    lv_obj_t *detail = settings_battery_label(hero, "详情", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    lv_obj_align(detail, LV_ALIGN_TOP_RIGHT, -22, 22);
    lv_obj_t *arrow = app_ui_image(hero, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 20);
    app_ui_icon_set_color(arrow, APP_UI_COLOR_FAINT);
    lv_obj_align(arrow, LV_ALIGN_TOP_RIGHT, 0, 25);
    state->state = settings_battery_label(hero, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    lv_obj_align(state->state, LV_ALIGN_BOTTOM_LEFT, 0, -30);
    state->meter = settings_ui_add_meter(hero, APP_UI_COLOR_SUCCESS);
    lv_obj_set_height(state->meter, 12);
    lv_obj_align(state->meter, LV_ALIGN_BOTTOM_MID, 0, -12);

    lv_obj_t *group = app_ui_group_create(content);
    lv_obj_t *row = app_ui_group_add_switch(group, "省电模式", NULL, _battery_toggle, state, &state->toggle);
    const int row_height = lv_display_get_vertical_resolution(lv_obj_get_display(content)) < 480 ? 60 : 76;
    lv_obj_set_height(row, row_height);
    state->options = app_ui_group_add_entry(group, "省电与提醒", &state->summary,
                                            settings_ui_open_page_event, (void *)SETTINGS_PAGE_BATTERY_OPTIONS);
    lv_obj_set_height(state->options, row_height);
    lv_obj_set_style_pad_column(state->options, 6, 0);
    lv_obj_t *card = settings_battery_card(content, 104, settings_ui_open_page_event,
                                           (void *)SETTINGS_PAGE_BATTERY_USAGE);
    lv_obj_t *title = settings_battery_label(card, "电池用量", APP_THEME_FONT_BODY, APP_UI_COLOR_TEXT);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 10);
    lv_obj_t *period = settings_battery_label(card, "24 小时", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    lv_obj_align(period, LV_ALIGN_TOP_RIGHT, -22, 13);
    arrow = app_ui_image(card, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 20);
    app_ui_icon_set_color(arrow, APP_UI_COLOR_FAINT);
    lv_obj_align(arrow, LV_ALIGN_TOP_RIGHT, 0, 16);
    settings_battery_chart_create(&state->chart, card, 52, true);
    state->timer = app_ui_timer_create_passive(_battery_timer, 1000U, state);
    _battery_render(state, true);
}

static void _battery_resume(const app_manager_page_context_t *context)
{
    battery_page_t *state = context->state;
    power_service_battery_enable(true);
    _battery_render(state, true);
    if (state->timer)
    {
        lv_timer_resume(state->timer);
    }
}

static esp_err_t _battery_pause(const app_manager_page_context_t *context)
{
    battery_page_t *state = context->state;
    if (state->timer)
    {
        lv_timer_pause(state->timer);
    }
    power_service_battery_enable(false);
    return ESP_OK;
}

static void _battery_unmount(const app_manager_page_context_t *context)
{
    battery_page_t *state = context->state;
    if (state->timer)
    {
        lv_timer_delete(state->timer);
    }
    app_ui_page_destroy(&state->page);
    settings_battery_chart_release(&state->chart);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_battery_ops =
{
    .mount = _battery_mount,
    .resume = _battery_resume,
    .pause = _battery_pause,
    .unmount = _battery_unmount,
};

const app_manager_page_definition_t settings_battery_page_definition =
{
    .ops = &s_battery_ops,
    .memory_size = sizeof(battery_page_t),
};
