#define DBG_TAG "clock_stopwatch"
#include "mt_log.h"

#include "clock_app_internal.h"

#include <string.h>

typedef struct clock_stopwatch_state
{
    app_ui_page_t page;
    lv_obj_t *display_card;
    lv_obj_t *value_label;
    lv_obj_t *ms_label;
    lv_obj_t *hint_label;
    lv_obj_t *minute_bar;
    lv_obj_t *last_lap_label;
    lv_obj_t *lap_summary;
    lv_obj_t *btn_primary;
    lv_obj_t *btn_lap;
    lv_obj_t *options;
    lv_obj_t *sheet;
    lv_timer_t *refresh_timer;
    uint64_t lap_start_ms;
    uint64_t last_lap_ms;
    uint64_t fastest_lap_ms;
    uint32_t lap_count;
    uint32_t last_minute_progress;
    char last_value[12];
    char last_ms[6];
    timer_service_state_t last_state;
    bool state_valid;
} clock_stopwatch_state_t;

_Static_assert(sizeof(clock_stopwatch_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Stopwatch page state exceeds the lifecycle arena slot");

static void _stopwatch_format_lap(uint64_t milliseconds, char *output,
                                  size_t output_size)
{
    const uint32_t minutes = (uint32_t)(milliseconds / 60000U);
    const uint32_t seconds = (uint32_t)((milliseconds / 1000U) % 60U);
    const uint32_t hundredths = (uint32_t)((milliseconds / 10U) % 100U);
    (void)snprintf(output, output_size, "%02u:%02u.%02u",
                   (unsigned)minutes, (unsigned)seconds,
                   (unsigned)hundredths);
}

static void _stopwatch_render_laps(clock_stopwatch_state_t *state)
{
    char text[80];
    if (state->lap_count == 0U)
    {
        lv_label_set_text(state->last_lap_label, "还没有分段");
        lv_label_set_text(state->lap_summary, "开始后可记录每一圈");
        return;
    }
    char last[16];
    char fastest[16];
    _stopwatch_format_lap(state->last_lap_ms, last, sizeof(last));
    (void)snprintf(text, sizeof(text), "最近 %s", last);
    lv_label_set_text(state->last_lap_label, text);
    _stopwatch_format_lap(state->fastest_lap_ms, fastest, sizeof(fastest));
    (void)snprintf(text, sizeof(text), "第 %u 段 · 最快 %s",
                   (unsigned)state->lap_count, fastest);
    lv_label_set_text(state->lap_summary, text);
}

static void _stopwatch_render(clock_stopwatch_state_t *state)
{
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK)
    {
        return;
    }
    const timer_service_state_t view = snapshot.stopwatch_state;
    char text[12];
    clock_ui_format_mmss((uint32_t)(snapshot.stopwatch_elapsed_ms / 1000U *
                                    1000U), text, sizeof(text));
    if (strcmp(state->last_value, text) != 0)
    {
        (void)snprintf(state->last_value, sizeof(state->last_value), "%s",
                       text);
        lv_label_set_text(state->value_label, text);
    }
    char ms[6];
    (void)snprintf(ms, sizeof(ms), ".%03u",
                   (unsigned)(snapshot.stopwatch_elapsed_ms % 1000U));
    if (strcmp(state->last_ms, ms) != 0)
    {
        (void)snprintf(state->last_ms, sizeof(state->last_ms), "%s", ms);
        lv_label_set_text(state->ms_label, ms);
    }
    const uint32_t minute_progress =
        (uint32_t)((snapshot.stopwatch_elapsed_ms % 60000ULL) / 600U);
    if (state->last_minute_progress != minute_progress)
    {
        state->last_minute_progress = minute_progress;
        lv_bar_set_value(state->minute_bar, (int32_t)minute_progress,
                         LV_ANIM_OFF);
    }
    if (state->refresh_timer != NULL)
    {
        lv_timer_set_period(state->refresh_timer,
                            view == TIMER_SERVICE_RUNNING ? 50U : 250U);
    }
    if (!state->state_valid || state->last_state != view)
    {
        state->state_valid = true;
        state->last_state = view;
        app_ui_sheet_dismiss(state->sheet);
        state->sheet = NULL;
        clock_ui_controls_set(state->btn_primary, NULL, view);
        const bool running = view == TIMER_SERVICE_RUNNING;
        const bool paused = view == TIMER_SERVICE_PAUSED;
        lv_label_set_text(state->hint_label, running ? "正在计时" : paused ? "已暂停" : "轻触开始计时");
        lv_obj_set_hidden(state->options, !running && !paused);
        lv_obj_set_hidden(state->btn_lap, !running);
        lv_obj_set_style_text_color(state->value_label, lv_color_hex(paused ?
                CLOCK_COLOR_SOFT : CLOCK_COLOR_INK), 0);
        if (state->lap_count == 0U)
        {
            lv_label_set_text(state->lap_summary, running ? "轻触旗帜记录分段" :
                              paused ? "继续后可记录分段" : "开始后可记录每一圈");
        }
        clock_ui_pulse(state->display_card);
    }
}

static void _stopwatch_refresh(lv_timer_t *timer)
{
    _stopwatch_render(lv_timer_get_user_data(timer));
}

static void _stopwatch_primary_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    clock_stopwatch_state_t *state = lv_event_get_user_data(event);
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "状态读取失败");
        return;
    }
    esp_err_t result = ESP_OK;
    if (snapshot.stopwatch_state == TIMER_SERVICE_RUNNING)
    {
        result = timer_service_stopwatch_pause();
    }
    else
    {
        result = timer_service_stopwatch_start();
    }
    if (result != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "操作失败");
    }
    _stopwatch_render(state);
}

static void _stopwatch_close(lv_event_t *event)
{
    clock_stopwatch_state_t *state = lv_event_get_user_data(event);
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _stopwatch_lap_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    clock_stopwatch_state_t *state = lv_event_get_user_data(event);
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK ||
            snapshot.stopwatch_state != TIMER_SERVICE_RUNNING)
    {
        return;
    }
    const uint64_t elapsed = snapshot.stopwatch_elapsed_ms;
    state->last_lap_ms = elapsed - state->lap_start_ms;
    state->lap_start_ms = elapsed;
    ++state->lap_count;
    if (state->lap_count == 1U || state->last_lap_ms < state->fastest_lap_ms)
    {
        state->fastest_lap_ms = state->last_lap_ms;
    }
    _stopwatch_render_laps(state);
    clock_ui_pulse(state->last_lap_label);
}

static void _stopwatch_reset_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    clock_stopwatch_state_t *state = lv_event_get_user_data(event);
    _stopwatch_close(event);
    if (timer_service_stopwatch_reset() != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "重置失败，请重试");
        return;
    }
    state->lap_start_ms = 0U;
    state->last_lap_ms = 0U;
    state->fastest_lap_ms = 0U;
    state->lap_count = 0U;
    state->last_minute_progress = UINT32_MAX;
    _stopwatch_render_laps(state);
    _stopwatch_render(state);
}

static void _stopwatch_options(lv_event_t *event)
{
    clock_stopwatch_state_t *state = lv_event_get_user_data(event);
    _stopwatch_render(state);
    state->sheet = app_ui_options_open(state->page.root, "秒表选项", _stopwatch_close, state);
    if (state->sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->sheet, "重置秒表", true, _stopwatch_reset_event, state);
}

static void _stopwatch_mount(const app_manager_page_context_t *context)
{
    clock_stopwatch_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->last_minute_progress = UINT32_MAX;
    clock_ui_page_create(&state->page, "秒表");
    state->options = app_ui_page_set_action(&state->page, APP_IMAGE_UI_MORE, LV_SYMBOL_LIST,
                                            _stopwatch_options, state);
    lv_obj_set_style_bg_color(state->options,
                              lv_color_hex(CLOCK_COLOR_PANEL), 0);
    app_ui_icon_button_set_color(state->options, CLOCK_COLOR_INK);

    state->display_card = clock_ui_card_create(state->page.content);
    lv_obj_set_height(state->display_card, 0);
    lv_obj_set_flex_grow(state->display_card, 1);
    lv_obj_set_style_min_height(state->display_card, 200, 0);
    lv_obj_set_style_bg_opa(state->display_card, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(state->display_card, 12, 0);
    lv_obj_set_style_pad_row(state->display_card, 4, 0);

    state->hint_label = clock_ui_label_create(state->display_card,
        "轻触开始计时", APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);

    lv_obj_t *value_row = lv_obj_create(state->display_card);
    lv_obj_remove_style_all(value_row);
    lv_obj_set_width(value_row, LV_SIZE_CONTENT);
    lv_obj_set_height(value_row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(value_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(value_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(value_row, 2, 0);
    app_ui_make_passive(value_row, false);

    state->value_label = lv_label_create(value_row);
    lv_obj_set_style_text_color(state->value_label,
                                lv_color_hex(CLOCK_COLOR_INK), 0);
    lv_obj_set_style_text_font(state->value_label,
                               app_ui_font(APP_THEME_FONT_TITLE), 0);
    lv_label_set_text(state->value_label, "00:00");
    app_ui_make_passive(state->value_label, false);

    state->ms_label = lv_label_create(value_row);
    lv_obj_set_style_text_color(state->ms_label,
                                lv_color_hex(CLOCK_COLOR_SOFT), 0);
    lv_obj_set_style_text_font(state->ms_label,
                               app_ui_font(APP_THEME_FONT_HEAD), 0);
    lv_obj_set_style_pad_bottom(state->ms_label, 8, 0);
    lv_label_set_text(state->ms_label, ".000");
    app_ui_make_passive(state->ms_label, false);

    lv_obj_t *rail = lv_obj_create(state->display_card);
    lv_obj_remove_style_all(rail);
    lv_obj_set_width(rail, LV_PCT(100));
    lv_obj_set_height(rail, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(rail, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(rail, 4, 0);
    app_ui_make_passive(rail, false);

    state->minute_bar = lv_bar_create(rail);
    lv_obj_set_width(state->minute_bar, LV_PCT(100));
    lv_obj_set_height(state->minute_bar, 5);
    lv_bar_set_range(state->minute_bar, 0, 100);
    lv_bar_set_value(state->minute_bar, 0, LV_ANIM_OFF);
    lv_bar_set_mode(state->minute_bar, LV_BAR_MODE_RANGE);
    lv_obj_set_style_radius(state->minute_bar, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(state->minute_bar,
                              lv_color_hex(CLOCK_COLOR_TRACK), 0);
    lv_obj_set_style_bg_opa(state->minute_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(state->minute_bar, LV_RADIUS_CIRCLE,
                            LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(state->minute_bar,
                              lv_color_hex(CLOCK_COLOR_COUNTDOWN),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(state->minute_bar, LV_OPA_COVER,
                            LV_PART_INDICATOR);
    app_ui_make_passive(state->minute_bar, false);

    lv_obj_t *ticks = lv_scale_create(rail);
    lv_obj_remove_style_all(ticks);
    app_ui_make_passive(ticks, false);
    lv_obj_set_width(ticks, LV_PCT(100));
    lv_obj_set_height(ticks, 12);
    lv_scale_set_mode(ticks, LV_SCALE_MODE_HORIZONTAL_BOTTOM);
    lv_scale_set_total_tick_count(ticks, 13);
    lv_scale_set_major_tick_every(ticks, 3);
    lv_scale_set_label_show(ticks, false);
    lv_obj_set_style_length(ticks, 4, LV_PART_ITEMS);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(ticks, lv_color_hex(CLOCK_COLOR_TRACK),
                                LV_PART_ITEMS);
    lv_obj_set_style_length(ticks, 9, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(ticks,
                                lv_color_hex(CLOCK_COLOR_COUNTDOWN),
                                LV_PART_INDICATOR);

    lv_obj_t *scale = lv_obj_create(rail);
    lv_obj_remove_style_all(scale);
    lv_obj_set_width(scale, LV_PCT(100));
    lv_obj_set_height(scale, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(scale, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(scale, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(scale, false);
    lv_obj_t *left_scale = clock_ui_label_create(scale, "0 秒",
        APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);
    lv_obj_set_width(left_scale, LV_SIZE_CONTENT);
    lv_obj_t *right_scale = clock_ui_label_create(scale, "60 秒",
        APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);
    lv_obj_set_width(right_scale, LV_SIZE_CONTENT);

    lv_obj_t *laps = clock_ui_card_create(state->page.content);
    lv_obj_set_height(laps, 72);
    lv_obj_set_style_radius(laps, 10, 0);
    lv_obj_set_style_pad_all(laps, 10, 0);
    lv_obj_set_style_pad_row(laps, 0, 0);
    state->last_lap_label = clock_ui_label_create(laps, "还没有分段",
        APP_THEME_FONT_HEAD, CLOCK_COLOR_INK);
    state->lap_summary = clock_ui_label_create(laps, "开始后可记录每一圈",
        APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);

    state->btn_primary = clock_ui_primary_create(state->page.content, _stopwatch_primary_event, state);
    /* Keep play and pause at the same point. The 64 px lap target leaves
     * a 24 px gap to the central 80 px button on both panels. */
    state->btn_lap = app_ui_icon_button_create(lv_obj_get_parent(state->btn_primary),
        APP_IMAGE_UI_LAP, LV_SYMBOL_PLUS, 64, APP_UI_BUTTON_SECONDARY, _stopwatch_lap_event, state);
    lv_obj_set_style_bg_color(state->btn_lap,
                              lv_color_hex(CLOCK_COLOR_PANEL), 0);
    app_ui_icon_button_set_color(state->btn_lap, CLOCK_COLOR_COUNTDOWN);
    lv_obj_set_ignore_layout(state->btn_lap, true);
    lv_obj_align(state->btn_lap, LV_ALIGN_CENTER, 96, 0);
    state->refresh_timer = app_ui_timer_create_passive(_stopwatch_refresh, 250U, state);
    _stopwatch_render_laps(state);
    _stopwatch_render(state);
}

static esp_err_t _stopwatch_pause(const app_manager_page_context_t *context)
{
    clock_stopwatch_state_t *state = context->state;
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _stopwatch_resume(const app_manager_page_context_t *context)
{
    clock_stopwatch_state_t *state = context->state;
    state->last_state = TIMER_SERVICE_IDLE;
    state->state_valid = false;
    state->last_value[0] = '\0';
    state->last_ms[0] = '\0';
    state->last_minute_progress = UINT32_MAX;
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _stopwatch_render(state);
}

static void _stopwatch_unmount(const app_manager_page_context_t *context)
{
    clock_stopwatch_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_clock_stopwatch_ops =
{
    .mount = _stopwatch_mount,
    .resume = _stopwatch_resume,
    .pause = _stopwatch_pause,
    .unmount = _stopwatch_unmount,
};

const app_manager_page_definition_t clock_stopwatch_page_definition =
{
    .ops = &s_clock_stopwatch_ops,
    .memory_size = sizeof(clock_stopwatch_state_t),
};
