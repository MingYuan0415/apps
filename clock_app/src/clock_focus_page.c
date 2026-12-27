#define DBG_TAG "clock_focus"
#include "mt_log.h"

#include "clock_app_internal.h"

#include <string.h>

typedef struct
{
    uint32_t work_ms;
    uint32_t break_ms;
} clock_focus_preset_t;

static const clock_focus_preset_t k_presets[3] =
{
    {25U * 60000U, 5U * 60000U},
    {45U * 60000U, 10U * 60000U},
    {50U * 60000U, 10U * 60000U},
};
static const char *const k_preset_text[3] = {"25 分 / 5 分", "45 分 / 10 分", "50 分 / 10 分"};

typedef struct clock_focus_state
{
    app_ui_page_t page;
    lv_obj_t *progress;
    lv_obj_t *value_label;
    lv_obj_t *phase_label;
    lv_obj_t *cycle_label;
    lv_obj_t *plan_label;
    lv_obj_t *options;
    lv_obj_t *sheet;
    lv_obj_t *btn_primary;
    lv_timer_t *refresh_timer;
    uint32_t preset;
    uint32_t last_color;
    uint32_t last_cycles;
    char last_value[12];
    char last_phase_text[16];
    char last_plan[64];
    timer_service_state_t last_state;
    timer_service_focus_phase_t last_phase;
    bool state_valid;
} clock_focus_state_t;

_Static_assert(sizeof(clock_focus_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Focus page state exceeds the lifecycle arena slot");

static void _focus_show_phase(clock_focus_state_t *state, const char *text)
{
    if (strcmp(state->last_phase_text, text) == 0)
    {
        return;
    }
    (void)snprintf(state->last_phase_text, sizeof(state->last_phase_text),
                   "%s", text);
    lv_label_set_text(state->phase_label, text);
}

static uint32_t _focus_phase_progress(const timer_service_snapshot_t *snapshot)
{
    const uint32_t total = snapshot->focus_phase ==
                           TIMER_SERVICE_FOCUS_WORK ?
                           snapshot->focus_work_ms :
                           snapshot->focus_break_ms;
    if (total == 0U || snapshot->focus_remaining_ms > total)
    {
        return 0U;
    }
    return (uint32_t)(((uint64_t)(total - snapshot->focus_remaining_ms) *
                       100U) / total);
}

static void _focus_render(clock_focus_state_t *state)
{
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK)
    {
        return;
    }
    const timer_service_state_t view = snapshot.focus_state;
    const bool running = view == TIMER_SERVICE_RUNNING ||
                         view == TIMER_SERVICE_PAUSED;
    char value[12];
    char text[64];
    clock_ui_format_mmss(running ? snapshot.focus_remaining_ms :
                         k_presets[state->preset].work_ms, value,
                         sizeof(value));
    if (strcmp(state->last_value, value) != 0)
    {
        (void)snprintf(state->last_value, sizeof(state->last_value), "%s",
                       value);
        lv_label_set_text(state->value_label, value);
    }
    const timer_service_focus_phase_t phase = snapshot.focus_phase;
    const uint32_t phase_total = phase == TIMER_SERVICE_FOCUS_WORK ?
                                 snapshot.focus_work_ms :
                                 snapshot.focus_break_ms;
    const uint32_t accent = view == TIMER_SERVICE_RUNNING ?
                            CLOCK_COLOR_COUNTDOWN : CLOCK_COLOR_SOFT;
    const uint32_t fill = view == TIMER_SERVICE_RUNNING ?
                          0x18506AU : CLOCK_COLOR_TRACK;
    if (state->last_color != accent)
    {
        state->last_color = accent;
        lv_obj_set_style_bg_color(state->progress, lv_color_hex(fill),
                                  LV_PART_INDICATOR);
        lv_obj_set_style_text_color(state->phase_label,
                                    lv_color_hex(accent), 0);
    }
    if (state->last_cycles != snapshot.focus_completed_cycles)
    {
        state->last_cycles = snapshot.focus_completed_cycles;
        char cycle_text[32];
        (void)snprintf(cycle_text, sizeof(cycle_text), "已完成 %u 轮",
                       (unsigned)snapshot.focus_completed_cycles);
        lv_label_set_text(state->cycle_label, cycle_text);
    }

    const uint32_t progress = running ? _focus_phase_progress(&snapshot) : 0U;
    lv_bar_set_value(state->progress, (int32_t)progress, LV_ANIM_OFF);
    if (running)
    {
        const uint32_t phase_left = (phase_total + 59999U) / 60000U;
        (void)snprintf(text, sizeof(text), "%s %u 分 · 本轮 %u%%",
                       phase == TIMER_SERVICE_FOCUS_WORK ? "专注" : "休息",
                       (unsigned)phase_left, (unsigned)progress);
    }
    else
    {
        (void)snprintf(text, sizeof(text), "%u 分专注 · %u 分休息",
                       (unsigned)(k_presets[state->preset].work_ms / 60000U),
                       (unsigned)(k_presets[state->preset].break_ms / 60000U));
    }
    if (strcmp(state->last_plan, text) != 0)
    {
        (void)snprintf(state->last_plan, sizeof(state->last_plan), "%s", text);
        lv_label_set_text(state->plan_label, text);
    }

    const char *phase_text = "准备";
    if (view == TIMER_SERVICE_PAUSED)
    {
        phase_text = "已暂停";
    }
    else if (view == TIMER_SERVICE_RUNNING)
    {
        phase_text = phase == TIMER_SERVICE_FOCUS_WORK ? "专注中" : "休息中";
    }
    _focus_show_phase(state, phase_text);
    if (state->last_phase != phase)
    {
        state->last_phase = phase;
        if (view == TIMER_SERVICE_RUNNING)
        {
            clock_ui_pulse(state->phase_label);
        }
    }
    if (!state->state_valid || state->last_state != view)
    {
        state->state_valid = true;
        state->last_state = view;
        app_ui_sheet_dismiss(state->sheet);
        state->sheet = NULL;
        clock_ui_controls_set(state->btn_primary, state->options, view);
        clock_ui_pulse(state->progress);
    }
}

static void _focus_refresh(lv_timer_t *timer)
{
    _focus_render(lv_timer_get_user_data(timer));
}

static void _focus_close(lv_event_t *event)
{
    clock_focus_state_t *state = lv_event_get_user_data(event);
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _focus_choose(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    clock_focus_state_t *state = lv_event_get_user_data(event);
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "状态读取失败");
        return;
    }
    const uint32_t index = (uint32_t)(uintptr_t)lv_obj_get_user_data(lv_event_get_current_target(event));
    _focus_close(event);
    if (snapshot.focus_state == TIMER_SERVICE_RUNNING ||
            snapshot.focus_state == TIMER_SERVICE_PAUSED)
    {
        _focus_render(state);
        return;
    }
    if (index < 3U)
    {
        state->preset = index;
    }
    _focus_render(state);
    clock_ui_pulse(state->value_label);
}

static void _focus_primary_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    clock_focus_state_t *state = lv_event_get_user_data(event);
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "状态读取失败");
        return;
    }
    esp_err_t result = ESP_OK;
    switch (snapshot.focus_state)
    {
    case TIMER_SERVICE_RUNNING:
        result = timer_service_focus_pause();
        break;
    case TIMER_SERVICE_PAUSED:
        result = timer_service_focus_resume();
        break;
    default:
        result = timer_service_focus_start(k_presets[state->preset].work_ms,
                                           k_presets[state->preset].break_ms);
        break;
    }
    if (result == ESP_ERR_INVALID_STATE)
    {
        (void)app_ui_toast_show(state->page.root, "倒计时进行中，无法开始专注");
        return;
    }
    if (result != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "操作失败");
        return;
    }
    _focus_render(state);
}

static void _focus_reset_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    clock_focus_state_t *state = lv_event_get_user_data(event);
    _focus_close(event);
    if (timer_service_focus_reset() != ESP_OK)
    {
        (void)app_ui_toast_show(state->page.root, "重置失败，请重试");
    }
    _focus_render(state);
}

static void _focus_options(lv_event_t *event)
{
    clock_focus_state_t *state = lv_event_get_user_data(event);
    _focus_render(state);
    const bool active = state->last_state == TIMER_SERVICE_RUNNING ||
                        state->last_state == TIMER_SERVICE_PAUSED;
    state->sheet = app_ui_options_open(state->page.root, active ? "专注选项" : "专注 / 休息",
                                       _focus_close, state);
    if (state->sheet == NULL)
    {
        return;
    }
    if (active)
    {
        (void)app_ui_sheet_add_action(state->sheet, "重置专注", true, _focus_reset_event, state);
        return;
    }
    for (size_t index = 0U; index < 3U; ++index)
    {
        (void)clock_ui_choice(state->sheet, k_preset_text[index], index, index == state->preset,
                              _focus_choose, state);
    }
}

static void _focus_mount(const app_manager_page_context_t *context)
{
    clock_focus_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    clock_ui_page_create(&state->page, "专注");
    state->options = app_ui_page_set_action(&state->page, APP_IMAGE_UI_EDIT, LV_SYMBOL_EDIT,
                                            _focus_options, state);
    lv_obj_t *stage = lv_obj_create(state->page.content);
    lv_obj_remove_style_all(stage);
    lv_obj_set_size(stage, LV_PCT(100), 0);
    lv_obj_set_flex_grow(stage, 1);
    lv_obj_set_flex_flow(stage, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(stage, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(stage, APP_UI_GAP, 0);
    app_ui_make_passive(stage, false);
    /* A vertical bar fills from the bottom with the completed share of this phase. */
    state->progress = lv_bar_create(stage);
    lv_obj_set_size(state->progress, 212, 232);
    lv_bar_set_range(state->progress, 0, 100);
    /* Inset the fill inside the rounded frame so it never paints over the rim
     * or requires an extra masked draw layer as the height changes. */
    lv_obj_set_style_pad_all(state->progress, 12, 0);
    lv_obj_set_style_radius(state->progress, 32, 0);
    lv_obj_set_style_radius(state->progress, 20, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(state->progress,
                              lv_color_hex(CLOCK_COLOR_PANEL), 0);
    lv_obj_set_style_bg_color(state->progress,
                              lv_color_hex(CLOCK_COLOR_TRACK),
                              LV_PART_INDICATOR);
    lv_obj_set_style_border_width(state->progress, 2, 0);
    lv_obj_set_style_border_color(state->progress,
                                  lv_color_hex(CLOCK_COLOR_TRACK), 0);
    app_ui_make_passive(state->progress, false);
    state->phase_label = clock_ui_label_create(state->progress, "准备",
        APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);
    lv_obj_align(state->phase_label, LV_ALIGN_CENTER, 0, -54);
    state->value_label = clock_ui_label_create(state->progress, "25:00",
        APP_THEME_FONT_HUGE, CLOCK_COLOR_INK);
    lv_obj_center(state->value_label);
    state->cycle_label = clock_ui_label_create(state->progress, "已完成 0 轮",
        APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);
    lv_obj_align(state->cycle_label, LV_ALIGN_CENTER, 0, 54);
    state->plan_label = clock_ui_label_create(stage, "", APP_THEME_FONT_SMALL, CLOCK_COLOR_SOFT);
    state->btn_primary = clock_ui_primary_create(state->page.content, _focus_primary_event, state);
    state->refresh_timer = app_ui_timer_create_passive(_focus_refresh, 250U, state);
    _focus_render(state);
}

static esp_err_t _focus_pause(const app_manager_page_context_t *context)
{
    clock_focus_state_t *state = context->state;
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _focus_resume(const app_manager_page_context_t *context)
{
    clock_focus_state_t *state = context->state;
    state->last_state = TIMER_SERVICE_IDLE;
    state->state_valid = false;
    state->last_phase = TIMER_SERVICE_FOCUS_WORK;
    state->last_cycles = UINT32_MAX;
    state->last_value[0] = '\0';
    state->last_phase_text[0] = '\0';
    state->last_plan[0] = '\0';
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _focus_render(state);
}

static void _focus_unmount(const app_manager_page_context_t *context)
{
    clock_focus_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_clock_focus_ops =
{
    .mount = _focus_mount,
    .resume = _focus_resume,
    .pause = _focus_pause,
    .unmount = _focus_unmount,
};

const app_manager_page_definition_t clock_focus_page_definition =
{
    .ops = &s_clock_focus_ops,
    .memory_size = sizeof(clock_focus_state_t),
};
