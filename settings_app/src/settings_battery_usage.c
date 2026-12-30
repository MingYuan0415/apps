#include "settings_battery_chart.h"

typedef struct battery_usage_page
{
    app_ui_page_t page;
    settings_battery_chart_t chart;
    lv_obj_t *day_chip;
    lv_obj_t *power_chip;
    lv_obj_t *week_chip;
    lv_obj_t *chart_title;
    lv_obj_t *chart_value;
    lv_obj_t *caption;
    lv_obj_t *previous_group;
    lv_obj_t *previous_switch;
    lv_obj_t *summary_title;
    lv_obj_t *range;
    lv_obj_t *average;
    lv_obj_t *power_row;
    lv_obj_t *power;
    lv_obj_t *charging;
    lv_obj_t *mode[POWER_MODE_COUNT];
    lv_obj_t *apps;
    lv_obj_t *app_note;
    lv_obj_t *app_time[BATTERY_APPS];
    char ids[BATTERY_APPS][BATTERY_ID_BYTES];
    unsigned count;
    lv_timer_t *timer;
} battery_usage_page_t;

_Static_assert(sizeof(battery_usage_page_t) <= APP_MANAGER_PAGE_STATE_BYTES, "Usage state exceeds slot");

static void _usage_duration(lv_obj_t *label, uint32_t ms)
{
    const unsigned seconds = ms / 1000;
    const unsigned minutes = seconds / 60;
    char text[48];
    if (ms && !seconds)
    {
        snprintf(text, sizeof(text), "不足 1 秒");
    }
    else if (minutes >= 60)
    {
        snprintf(text, sizeof(text), "%u 小时 %u 分", minutes / 60, minutes % 60);
    }
    else if (minutes)
    {
        snprintf(text, sizeof(text), "%u 分 %u 秒", minutes, seconds % 60);
    }
    else
    {
        snprintf(text, sizeof(text), "%u 秒", seconds);
    }
    app_ui_label_set_text_if(label, text);
}

static const char *_usage_name(const char *id)
{
    for (const app_manager_app_desc_t *app = app_manager_builtin_list_open(); app;
            app = app_manager_builtin_list_get_next(app))
    {
        if (strcmp(app->id, id) == 0)
        {
            return app->display_name ? app->display_name : app->name;
        }
    }
    return id;
}

static void _usage_apps(battery_usage_page_t *state, const battery_usage_t *usage)
{
    battery_status_t status;
    const bool tracking = battery_service_status(&status) == ESP_OK && status.prefs.track_apps;
    const unsigned count = tracking ? usage->app_count : 0;
    bool rebuild = count != state->count;
    for (unsigned i = 0; !rebuild && i < count; ++i)
    {
        rebuild = strcmp(state->ids[i], usage->apps[i].id) != 0;
    }
    if (rebuild)
    {
        lv_obj_clean(state->apps);
        for (unsigned i = 0; i < count; ++i)
        {
            memcpy(state->ids[i], usage->apps[i].id, BATTERY_ID_BYTES);
            state->app_time[i] = settings_ui_add_detail(state->apps, _usage_name(state->ids[i]), "");
        }
        state->count = count;
    }
    for (unsigned i = 0; i < count; ++i)
    {
        _usage_duration(state->app_time[i], usage->apps[i].milliseconds);
    }
    lv_obj_set_hidden(state->apps, count == 0);
    app_ui_label_set_text_if(state->app_note, !tracking ? "应用时长记录已关闭" :
                             count == 0 ? "暂无前台使用记录" : "仅统计亮屏和暗屏时长");
}

static void _usage_summary(battery_usage_page_t *state, const battery_usage_t *usage)
{
    const battery_day_t *day = &usage->selected;
    char text[64];
    const int selected = state->chart.day;
    if (selected == BATTERY_ALL_DAYS)
    {
        snprintf(text, sizeof(text), "近 7 天合计");
    }
    else if (selected == BATTERY_TODAY)
    {
        snprintf(text, sizeof(text), "%s", state->chart.previous ? "上次记录 · 最后一天" :
                 usage->dated ? "今天" : "本次开机 · 当前日");
    }
    else
    {
        snprintf(text, sizeof(text), "%d 天前", BATTERY_TODAY - selected);
    }
    app_ui_label_set_text_if(state->summary_title, text);
    if (day->samples)
    {
        if (day->minimum == day->maximum)
        {
            snprintf(text, sizeof(text), "%d%%", day->minimum);
        }
        else
        {
            snprintf(text, sizeof(text), "%d%% 至 %d%%", day->minimum, day->maximum);
        }
        app_ui_label_set_text_if(state->range, text);
        snprintf(text, sizeof(text), "%d%%", day->average);
        app_ui_label_set_text_if(state->average, text);
    }
    else
    {
        app_ui_label_set_text_if(state->range, "--");
        app_ui_label_set_text_if(state->average, "--");
    }
    lv_obj_set_hidden(state->power_row, day->average_mw == BATTERY_NO_POWER);
    if (day->average_mw != BATTERY_NO_POWER)
    {
        snprintf(text, sizeof(text), "%u mW", (unsigned)day->average_mw);
        app_ui_label_set_text_if(state->power, text);
    }
    uint32_t total = 0;
    for (int i = 0; i < POWER_MODE_COUNT; ++i)
    {
        total += day->mode_ms[i];
    }
    for (int i = 0; i < POWER_MODE_COUNT; ++i)
    {
        if (total)
        {
            _usage_duration(state->mode[i], day->mode_ms[i]);
        }
        else
        {
            app_ui_label_set_text_if(state->mode[i], "--");
        }
    }
    if (day->samples)
    {
        _usage_duration(state->charging, day->charging_ms);
    }
    else
    {
        app_ui_label_set_text_if(state->charging, "--");
    }
}

static void _usage_refresh(battery_usage_page_t *state)
{
    settings_battery_chart_t *chart = &state->chart;
    battery_status_t status;
    const bool previous = battery_service_status(&status) == ESP_OK && status.previous_available;
    lv_obj_set_hidden(state->previous_group, !previous);
    chart->previous = previous && lv_obj_has_state(state->previous_switch, LV_STATE_CHECKED);
    app_ui_chip_set_selected(state->day_chip, !chart->weekly && !chart->power);
    app_ui_chip_set_selected(state->power_chip, chart->power);
    app_ui_chip_set_selected(state->week_chip, chart->weekly);
    if (!settings_battery_chart_refresh(chart))
    {
        app_ui_label_set_text_if(state->caption, "用量记录暂不可用");
        return;
    }
    const battery_usage_t *usage = chart->report;
    char value[40] = "";
    char title[48] = "";
    if (chart->weekly)
    {
        snprintf(title, sizeof(title), "日均电量");
        if (chart->day >= 0 && usage->selected.samples)
        {
            snprintf(value, sizeof(value), "%d%%", usage->selected.average);
        }
        else
        {
            snprintf(value, sizeof(value), "%s", chart->day < 0 ? "7 天" : "--");
        }
    }
    else
    {
        const int index = chart->point >= 0 ? chart->point : BATTERY_BUCKETS - 1;
        const battery_point_t *point = &usage->points[index];
        const int ago = (BATTERY_BUCKETS - 1 - index) * 5;
        if (ago >= 60)
        {
            snprintf(title, sizeof(title), "%d小时%d分前", ago / 60, ago % 60);
        }
        else if (ago)
        {
            snprintf(title, sizeof(title), "约 %d 分钟前", ago);
        }
        else
        {
            snprintf(title, sizeof(title), "%s", chart->power ? "电芯功率" : "电量");
        }
        if (chart->power && point->power_mw != BATTERY_NO_POWER)
        {
            snprintf(value, sizeof(value), "%u mW", (unsigned)point->power_mw);
        }
        else if (!chart->power && point->level >= 0)
        {
            snprintf(value, sizeof(value), "%d%%", point->level);
        }
        else
        {
            snprintf(value, sizeof(value), "--");
        }
    }
    app_ui_label_set_text_if(state->chart_title, title);
    app_ui_label_set_text_if(state->chart_value, value);
    const char *action = chart->weekly ?
                         (chart->day < 0 ? "点按柱形查看单日" : "再点所选日期查看合计") :
                         "点按看记录，绿色表示充电";
    char caption[160];
    const char *window = chart->previous ? "上次未校时记录，时间以保存时为准\n" :
                         usage->dated ? "" : "未校时，仅显示本次开机记录\n";
    snprintf(caption, sizeof(caption), "%s%s", window, action);
    app_ui_label_set_text_if(state->caption, caption);
    _usage_summary(state, usage);
    _usage_apps(state, usage);
}

static void _usage_switch(lv_event_t *event)
{
    battery_usage_page_t *state = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    state->chart.weekly = target == state->week_chip;
    state->chart.power = target == state->power_chip;
    state->chart.day = state->chart.weekly ? BATTERY_ALL_DAYS : BATTERY_TODAY;
    state->chart.point = -1;
    _usage_refresh(state);
}

static void _usage_previous(lv_event_t *event)
{
    battery_usage_page_t *state = lv_event_get_user_data(event);
    state->chart.day = state->chart.weekly ? BATTERY_ALL_DAYS : BATTERY_TODAY;
    state->chart.point = -1;
    _usage_refresh(state);
}

static void _usage_pick(lv_event_t *event)
{
    battery_usage_page_t *state = lv_event_get_user_data(event);
    lv_indev_t *input = lv_event_get_indev(event);
    if (!input)
    {
        return;
    }
    lv_point_t point;
    lv_indev_get_point(input, &point);
    lv_area_t area;
    lv_obj_get_coords(state->chart.plot, &area);
    const int span = lv_area_get_width(&area) - 12;
    if (span <= 0)
    {
        return;
    }
    int x = point.x - area.x1 - 6;
    x = x < 0 ? 0 : x > span ? span : x;
    if (state->chart.weekly)
    {
        const int day = x * BATTERY_DAYS / (span + 1);
        state->chart.day = state->chart.day == day ? BATTERY_ALL_DAYS : day;
    }
    else
    {
        const int selected = (x * (BATTERY_BUCKETS - 1) + span / 2) / span;
        state->chart.point = state->chart.point == selected ? -1 : selected;
    }
    _usage_refresh(state);
}

static void _usage_timer(lv_timer_t *timer)
{
    _usage_refresh(lv_timer_get_user_data(timer));
}

static lv_obj_t *_usage_caption(lv_obj_t *parent)
{
    lv_obj_t *label = app_ui_add_body_label(parent, "");
    lv_obj_set_style_text_font(label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    return label;
}

static void _usage_mount(const app_manager_page_context_t *context)
{
    battery_usage_page_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "电池用量", true);
    lv_obj_t *content = state->page.content;
    lv_obj_t *tabs = settings_ui_add_segmented_row(content);
    state->day_chip = app_ui_chip_create(tabs, "24 小时", _usage_switch, state);
    state->power_chip = app_ui_chip_create(tabs, "功率", _usage_switch, state);
    state->week_chip = app_ui_chip_create(tabs, "7 天", _usage_switch, state);
    power_gauge_snapshot_t gauge = {0};
    (void)power_service_get_gauge(&gauge);
    lv_obj_set_hidden(state->power_chip, !gauge.supported);

    lv_obj_t *card = settings_battery_card(content, 214, NULL, NULL);
    state->chart_title = settings_battery_label(card, "", APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    lv_obj_align(state->chart_title, LV_ALIGN_TOP_LEFT, 0, 12);
    state->chart_value = settings_battery_label(card, "", APP_THEME_FONT_BODY, APP_UI_COLOR_TEXT);
    lv_obj_align(state->chart_value, LV_ALIGN_TOP_RIGHT, 0, 9);
    settings_battery_chart_create(&state->chart, card, 128, false);
    lv_obj_set_clickable(state->chart.plot, true);
    app_ui_click_only(state->chart.plot);
    lv_obj_add_event_cb(state->chart.plot, _usage_pick, LV_EVENT_CLICKED, state);
    state->caption = _usage_caption(content);
    state->previous_group = app_ui_group_create(content);
    (void)app_ui_group_add_switch(state->previous_group, "上次未校时记录", NULL,
                                  _usage_previous, state, &state->previous_switch);
    state->summary_title = app_ui_add_section(content, "今天");
    lv_obj_t *summary = app_ui_group_create(content);
    state->range = settings_ui_add_detail(summary, "电量范围", "--");
    state->average = settings_ui_add_detail(summary, "电量均值", "--");
    state->power_row = app_ui_group_add_value(summary, "功率均值", "--", &state->power);
    state->charging = settings_ui_add_detail(summary, "充电时长", "--");
    lv_label_set_text(_usage_caption(content), "均值按有效采样计算");

    lv_obj_t *modes = app_ui_group_create(content);
    const char *const names[POWER_MODE_COUNT] = {"亮屏", "暗屏", "息屏", "待机"};
    for (int i = 0; i < POWER_MODE_COUNT; ++i)
    {
        state->mode[i] = settings_ui_add_detail(modes, names[i], "--");
    }
    (void)app_ui_add_section(content, "应用前台时长");
    state->app_note = _usage_caption(content);
    state->apps = app_ui_group_create(content);
    state->timer = app_ui_timer_create_passive(_usage_timer, 5000, state);
    _usage_refresh(state);
}

static void _usage_resume(const app_manager_page_context_t *context)
{
    battery_usage_page_t *state = context->state;
    _usage_refresh(state);
    if (state->timer)
    {
        lv_timer_resume(state->timer);
    }
}

static esp_err_t _usage_pause(const app_manager_page_context_t *context)
{
    battery_usage_page_t *state = context->state;
    if (state->timer)
    {
        lv_timer_pause(state->timer);
    }
    return ESP_OK;
}

static void _usage_unmount(const app_manager_page_context_t *context)
{
    battery_usage_page_t *state = context->state;
    if (state->timer)
    {
        lv_timer_delete(state->timer);
    }
    app_ui_page_destroy(&state->page);
    settings_battery_chart_release(&state->chart);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_usage_ops =
{
    .mount = _usage_mount,
    .resume = _usage_resume,
    .pause = _usage_pause,
    .unmount = _usage_unmount,
};

const app_manager_page_definition_t settings_battery_usage_definition =
{
    .ops = &s_usage_ops,
    .memory_size = sizeof(battery_usage_page_t),
};
