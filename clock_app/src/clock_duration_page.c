#define DBG_TAG "clock_duration"
#include "mt_log.h"

#include "clock_app_internal.h"

#define CLOCK_DURATION_HOURS 12U

typedef struct clock_duration_state
{
    app_ui_page_t page;
    lv_obj_t *roller;
    lv_obj_t *summary_label;
    lv_obj_t *primary;
    lv_obj_t *previous;
    uint32_t hours;
    uint32_t minutes;
    bool minute_step;
} clock_duration_state_t;

_Static_assert(sizeof(clock_duration_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Duration page state exceeds the lifecycle arena slot");

static char s_hour_options[4 * (CLOCK_DURATION_HOURS + 1U)];
static char s_minute_options[3U * 60U];

static void _duration_build_options(void)
{
    size_t offset = 0U;
    for (uint32_t hour = 0U; hour <= CLOCK_DURATION_HOURS; ++hour)
    {
        offset += (size_t)snprintf(s_hour_options + offset,
                                   sizeof(s_hour_options) - offset,
                                   hour == 0U ? "%u" : "\n%u",
                                   (unsigned)hour);
    }
    offset = 0U;
    for (uint32_t minute = 0U; minute < 60U; ++minute)
    {
        offset += (size_t)snprintf(s_minute_options + offset,
                                   sizeof(s_minute_options) - offset,
                                   minute == 0U ? "%u" : "\n%u",
                                   (unsigned)minute);
    }
}

static void _duration_summary(clock_duration_state_t *state)
{
    const bool empty = state->hours == 0U && state->minutes == 0U;
    if (state->minute_step && empty)
    {
        lv_label_set_text(state->summary_label, "至少 1 分钟");
        lv_obj_add_state(state->primary, LV_STATE_DISABLED);
    }
    else
    {
        lv_label_set_text_fmt(state->summary_label, "%u 小时 %u 分钟",
                              (unsigned)state->hours, (unsigned)state->minutes);
        lv_obj_remove_state(state->primary, LV_STATE_DISABLED);
    }
}

static void _duration_step(clock_duration_state_t *state, bool minute_step)
{
    state->minute_step = minute_step;
    app_ui_page_set_title(&state->page, minute_step ? "选择分钟" : "选择小时");
    lv_roller_set_options(state->roller, minute_step ? s_minute_options : s_hour_options,
                          LV_ROLLER_MODE_NORMAL);
    lv_roller_set_selected(state->roller, minute_step ? state->minutes : state->hours, LV_ANIM_OFF);
    lv_obj_set_hidden(state->previous, !minute_step);
    app_ui_icon_button_set(state->primary, minute_step ? APP_IMAGE_UI_CHECK : APP_IMAGE_UI_FORWARD,
                           minute_step ? LV_SYMBOL_OK : LV_SYMBOL_RIGHT, APP_UI_BUTTON_PRIMARY);
    _duration_summary(state);
}

static void _duration_changed(lv_event_t *event)
{
    clock_duration_state_t *state = lv_event_get_user_data(event);
    uint32_t *selected = state->minute_step ? &state->minutes : &state->hours;
    *selected = lv_roller_get_selected(state->roller);
    _duration_summary(state);
}

static void _duration_action(lv_event_t *event)
{
    clock_duration_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_current_target(event) == state->previous || !state->minute_step)
    {
        _duration_step(state, !state->minute_step);
        return;
    }
    timer_service_snapshot_t snapshot;
    if (timer_service_get_snapshot(&snapshot) != ESP_OK ||
            snapshot.countdown_state == TIMER_SERVICE_RUNNING ||
            snapshot.countdown_state == TIMER_SERVICE_PAUSED ||
            (snapshot.countdown_state == TIMER_SERVICE_COMPLETED &&
             timer_service_countdown_reset() != ESP_OK))
    {
        (void)app_ui_toast_show(state->page.root, "请先结束当前倒计时");
        return;
    }
    const uint32_t total = state->hours * 60U + state->minutes;
    clock_ui_minutes_set(total);
    clock_ui_open_page_with_minutes(CLOCK_PAGE_COUNTDOWN, total);
}

static void _duration_new_intent(const app_manager_page_context_t *context)
{
    clock_duration_state_t *state = context->state;
    uint32_t minutes = clock_ui_minutes_get();
    (void)clock_ui_take_minutes_argument(&minutes);
    state->hours = minutes / 60U;
    state->minutes = minutes % 60U;
    state->minute_step = false;
    if (state->roller != NULL)
    {
        _duration_step(state, false);
    }
}

static void _duration_mount(const app_manager_page_context_t *context)
{
    clock_duration_state_t *state = context->state;
    _duration_build_options();
    app_ui_page_create_task(&state->page, "选择小时", APP_UI_PAGE_DIALOG);
    app_ui_page_set_palette(&state->page, &clock_palette);
    lv_obj_set_style_text_color(state->page.title, lv_color_hex(CLOCK_COLOR_INK), 0);
    lv_obj_t *stage = clock_ui_card_create(state->page.content);
    lv_obj_set_height(stage, 0);
    lv_obj_set_flex_grow(stage, 1);
    lv_obj_set_style_pad_all(stage, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(stage, APP_UI_GAP, 0);
    lv_obj_set_flex_align(stage, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    state->summary_label = clock_ui_label_create(stage, "", APP_THEME_FONT_HEAD, CLOCK_COLOR_INK);
    lv_obj_t *roller = lv_roller_create(stage);
    state->roller = roller;
    app_ui_roller_style(roller);
    lv_obj_set_style_text_color(roller, lv_color_hex(CLOCK_COLOR_SOFT), 0);
    lv_obj_set_style_bg_color(roller, lv_color_hex(CLOCK_COLOR_COUNTDOWN), LV_PART_SELECTED);
    lv_obj_set_style_text_color(roller, lv_color_hex(CLOCK_COLOR_BACKGROUND), LV_PART_SELECTED);
    lv_obj_set_style_radius(roller, 12, LV_PART_SELECTED);
    lv_obj_t *controls = app_ui_button_row_create(state->page.content, APP_UI_BUTTON_HEIGHT);
    lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(controls, 32, 0);
    state->previous = app_ui_icon_button_create(controls, APP_IMAGE_UI_BACK, LV_SYMBOL_LEFT,
        APP_UI_BUTTON_HEIGHT, APP_UI_BUTTON_SECONDARY, _duration_action, state);
    lv_obj_set_style_bg_color(state->previous, lv_color_hex(CLOCK_COLOR_PANEL), 0);
    state->primary = app_ui_icon_button_create(controls, APP_IMAGE_UI_FORWARD, LV_SYMBOL_RIGHT,
        APP_UI_BUTTON_HEIGHT, APP_UI_BUTTON_PRIMARY, _duration_action, state);
    lv_obj_set_style_opa(state->primary, LV_OPA_40, LV_STATE_DISABLED);
    _duration_step(state, state->minute_step);
    lv_obj_add_event_cb(roller, _duration_changed, LV_EVENT_VALUE_CHANGED, state);
}

static void _duration_unmount(const app_manager_page_context_t *context)
{
    clock_duration_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
    state->roller = NULL;
    state->summary_label = NULL;
    state->previous = NULL;
    state->primary = NULL;
}

static const app_manager_page_ops_t s_clock_duration_ops =
{
    .start = _duration_new_intent,
    .mount = _duration_mount,
    .new_intent = _duration_new_intent,
    .unmount = _duration_unmount,
};

const app_manager_page_definition_t clock_duration_page_definition =
{
    .ops = &s_clock_duration_ops,
    .memory_size = sizeof(clock_duration_state_t),
};
