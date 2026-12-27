#define DBG_TAG "weather_alerts"
#include "mt_log.h"

#include "weather_app_internal.h"
#include "weather_alert_text.h"
#include "apps_weather_alerts.h"

#include <stdio.h>
#include <string.h>

typedef struct weather_alert_row
{
    lv_obj_t *icon;
    lv_obj_t *subtitle;
    apps_weather_alert_phase_t phase;
} weather_alert_row_t;

typedef struct weather_alerts_state
{
    app_ui_page_t page;
    weather_sky_t sky;
    lv_obj_t *status_label;
    lv_obj_t *list;
    weather_alert_row_t rows[WEATHER_SERVICE_MAX_ALERTS];
    time_t last_time;
    int64_t next_change;
    const weather_service_snapshot_t *snapshot;
    event_bus_sub_handle_t subscription;
} weather_alerts_state_t;

typedef struct weather_alert_detail_state
{
    app_ui_page_t page;
    weather_sky_t sky;
    lv_obj_t *status_label;
    lv_obj_t *details;
    lv_obj_t *type_value;
    lv_obj_t *period_value;
    lv_obj_t *description_value;
    lv_obj_t *instruction_value;
    lv_obj_t *truncated_label;
    const weather_service_snapshot_t *snapshot;
    event_bus_sub_handle_t subscription;
    uint64_t selected_alert_key;
    apps_weather_alert_phase_t phase;
} weather_alert_detail_state_t;

_Static_assert(sizeof(weather_alerts_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Weather alerts state exceeds the lifecycle arena slot");
_Static_assert(sizeof(weather_alert_detail_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Weather alert detail state exceeds the lifecycle arena slot");

static void _weather_alert_format_period(const weather_service_time_t *starts_at,
        const weather_service_time_t *ends_at, char *output,
        size_t output_size)
{
    char start[24];
    char end[24];
    weather_ui_format_time(starts_at, "%m-%d %H:%M", start, sizeof(start));
    weather_ui_format_time(ends_at, "%m-%d %H:%M", end, sizeof(end));
    if (start[0] == '\0' || end[0] == '\0')
    {
        (void)snprintf(output, output_size, "%s - %s",
                       start[0] != '\0' ? start : "未提供",
                       end[0] != '\0' ? end : "未提供");
    }
    else if (strncmp(start, end, 5) == 0)
    {
        (void)snprintf(output, output_size, "%s - %s", start, end + 6);
    }
    else
    {
        (void)snprintf(output, output_size, "%s 起\n%s 止", start, end);
    }
}

static const weather_service_alert_t *_weather_alert_find_selected(
    const weather_service_snapshot_t *snapshot, uint64_t selected_alert_key)
{
    if (snapshot == NULL || !snapshot->alerts.meta.available)
    {
        return NULL;
    }
    for (uint8_t index = 0U; index < snapshot->alerts.count; ++index)
    {
        if (snapshot->alerts.items[index].key == selected_alert_key)
        {
            return &snapshot->alerts.items[index];
        }
    }
    return NULL;
}

static bool _weather_alerts_sync(const weather_service_snapshot_t **snapshot,
                                 const uint64_t *selected_key)
{
    const weather_service_snapshot_t *old = *snapshot;
    const weather_service_snapshot_t *next = NULL;
    (void)weather_service_snapshot_acquire(&next);
    bool changed = old == NULL || next == NULL;
    if (!changed && old != next)
    {
        if (selected_key == NULL)
        {
            changed = weather_ui_alerts_changed(&old->alerts, &next->alerts);
        }
        else
        {
            const weather_service_alert_t *before = _weather_alert_find_selected(old, *selected_key);
            const weather_service_alert_t *after = _weather_alert_find_selected(next, *selected_key);
            changed = old->alerts.meta.available != next->alerts.meta.available ||
                      old->alerts.meta.stale != next->alerts.meta.stale ||
                      old->alerts.meta.expired != next->alerts.meta.expired ||
                      ((before == NULL) != (after == NULL)) ||
                      (before != NULL && memcmp(before, after, sizeof(*before)) != 0);
        }
    }
    weather_ui_release_snapshot(snapshot);
    *snapshot = next;
    return changed;
}

static void _weather_alert_navigation_complete(esp_err_t result,
        void *context)
{
    (void)context;
    if (result != ESP_OK)
    {
        LOG_W("open alert detail failed: %s", esp_err_to_name(result));
    }
}

static void _weather_alert_open(lv_event_t *event)
{
    weather_alerts_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_CLICKED ||
            state->snapshot == NULL)
    {
        return;
    }
    uintptr_t index = (uintptr_t)lv_obj_get_user_data(
                          lv_event_get_target_obj(event));
    if (index == 0U || index > state->snapshot->alerts.count)
    {
        return;
    }
    const weather_alert_arguments_t arguments =
    {
        .alert_key = state->snapshot->alerts.items[index - 1U].key,
    };
    app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_WEATHER,
        .page_id = WEATHER_PAGE_DETAIL,
        .has_arguments = true,
        .arguments =
        {
            .version = APP_MANAGER_TYPED_BLOB_VERSION,
            .type = WEATHER_ARGUMENT_ALERT_KEY,
            .size = sizeof(arguments),
        },
        .transition =
        {
            .effect = APP_MANAGER_TRANSITION_DEFAULT,
        },
    };
    memcpy(request.arguments.payload, &arguments, sizeof(arguments));
    esp_err_t result = app_manager_navigate_async(
                           &request, _weather_alert_navigation_complete, NULL);
    if (result != ESP_OK)
    {
        LOG_W("failed to queue alert detail: %s", esp_err_to_name(result));
    }
}

static const char *_weather_alert_status(const weather_service_alert_t *alert, apps_weather_alert_phase_t phase)
{
    switch (phase)
    {
    case APPS_WEATHER_ALERT_ACTIVE:
        return weather_alert_status_text(alert->status);
    case APPS_WEATHER_ALERT_UPCOMING:
        return "未生效";
    case APPS_WEATHER_ALERT_ENDED:
        return "已结束";
    case APPS_WEATHER_ALERT_CANCELLED:
        return "已解除";
    default:
        return "状态未知";
    }
}

static void _weather_alert_add_action(weather_alerts_state_t *state, uint8_t index)
{
    const weather_service_alert_t *alert =
        &state->snapshot->alerts.items[index];
    lv_obj_t *button = weather_ui_action(state->list, LV_FLEX_FLOW_ROW, _weather_alert_open, state);
    lv_obj_set_style_pad_ver(button, APP_UI_GAP, 0);
    lv_obj_set_user_data(button, (void *)(uintptr_t)(index + 1U));
    lv_obj_t *content = weather_ui_container(button, LV_SIZE_CONTENT,
        LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(content, 0);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_style_pad_row(content, 4, 0);
    lv_obj_t *title = weather_ui_text_label(content, APP_THEME_FONT_BODY);
    lv_obj_set_width(title, LV_PCT(100));
    lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(title, lv_color_hex(WEATHER_COLOR_TEXT), 0);
    app_ui_make_passive(title, false);
    lv_label_set_text(title, alert->title[0] ? alert->title : "气象预警");
    char period[64];
    _weather_alert_format_period(&alert->starts_at, &alert->ends_at, period,
                                 sizeof(period));
    lv_obj_t *level = weather_ui_container(content, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(level, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_align(level, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    weather_alert_row_t *row = &state->rows[index];
    row->icon = weather_ui_symbol(level, LV_SYMBOL_WARNING, WEATHER_COLOR_WARNING);
    row->subtitle = weather_ui_caption(level, "", WEATHER_COLOR_MUTED);
    lv_obj_set_width(row->subtitle, 0);
    lv_obj_set_flex_grow(row->subtitle, 1);
    lv_obj_t *window = weather_ui_caption(content, "", WEATHER_COLOR_MUTED);
    lv_obj_set_width(window, LV_PCT(100));
    lv_label_set_text(window, period);
    weather_ui_symbol(button, LV_SYMBOL_RIGHT, WEATHER_COLOR_MUTED);
}

static void _weather_alerts_update_rows(weather_alerts_state_t *state, time_t now, bool rebuild)
{
    const weather_service_alerts_t *alerts = &state->snapshot->alerts;
    apps_weather_alert_phase_t phases[WEATHER_SERVICE_MAX_ALERTS];
    unsigned active = 0;
    state->next_change = 0;
    for (uint8_t i = 0; i < alerts->count; ++i)
    {
        const apps_weather_alert_window_t window = apps_weather_alert_window(&alerts->items[i], &alerts->meta, now);
        phases[i] = window.phase;
        if (window.phase == APPS_WEATHER_ALERT_ACTIVE)
        {
            ++active;
            if (rebuild)
            {
                _weather_alert_add_action(state, i);
            }
        }
        if (window.next_change > now && (!state->next_change || window.next_change < state->next_change))
        {
            state->next_change = window.next_change;
        }
    }
    /* Put active rows first on entry. Keep each touch target in place as the clock advances. */
    for (uint8_t i = 0; i < alerts->count; ++i)
    {
        weather_alert_row_t *row = &state->rows[i];
        if (!rebuild && row->phase == phases[i])
        {
            continue;
        }
        const bool urgent = phases[i] == APPS_WEATHER_ALERT_ACTIVE;
        if (rebuild && !urgent)
        {
            _weather_alert_add_action(state, i);
        }
        row->phase = phases[i];
        lv_obj_set_hidden(row->icon, !urgent);
        const weather_service_alert_t *alert = &alerts->items[i];
        char text[128];
        snprintf(text, sizeof(text), "%s · %s", weather_alert_severity_text(alert->severity),
                 _weather_alert_status(alert, row->phase));
        weather_ui_status(row->subtitle, text, urgent ? APP_UI_STATUS_ERROR : APP_UI_STATUS_NEUTRAL);
    }
    char text[96];
    const char *freshness = alerts->meta.expired ? "，数据已过期" :
                            alerts->meta.stale ? "，使用缓存数据" : now <= 0 ? "，时间未校准" : "";
    const char *truncated = alerts->truncated ? "，列表已截断" : "";
    if (!freshness[0] && active != alerts->count)
    {
        snprintf(text, sizeof(text), "生效 %u 条 · 共 %u 条%s", active, (unsigned)alerts->count, truncated);
    }
    else
    {
        snprintf(text, sizeof(text), "共 %u 条气象预警%s%s", (unsigned)alerts->count, freshness, truncated);
    }
    weather_ui_status(state->status_label, text, freshness[0] || alerts->truncated ?
                      APP_UI_STATUS_WARNING : APP_UI_STATUS_NEUTRAL);
}

static void _weather_alerts_render(weather_alerts_state_t *state, time_t now)
{
    lv_obj_clean(state->list);
    if (state->snapshot == NULL || !state->snapshot->alerts.meta.available)
    {
        weather_service_status_snapshot_t status = {0};
        if (weather_service_get_status(&status) == ESP_OK &&
                status.state != WEATHER_SERVICE_STATE_READY)
        {
            weather_ui_status(state->status_label,
                              weather_ui_state_short_text(status.state),
                              weather_ui_state_color(status.state));
        }
        else
        {
            weather_ui_status(state->status_label, "预警数据不可用",
                              APP_UI_STATUS_WARNING);
        }
        return;
    }
    if (state->snapshot->alerts.count == 0U)
    {
        if (state->snapshot->alerts.meta.expired)
        {
            weather_ui_status(state->status_label,
                              "预警数据已过期，当前预警未知",
                              APP_UI_STATUS_WARNING);
        }
        else if (state->snapshot->alerts.meta.stale)
        {
            weather_ui_status(state->status_label,
                              "预警数据来自缓存，当前预警未知",
                              APP_UI_STATUS_WARNING);
        }
        else
        {
            weather_ui_status(state->status_label, "当前没有生效预警",
                              APP_UI_STATUS_SUCCESS);
        }
        return;
    }
    _weather_alerts_update_rows(state, now, true);
}

static void _weather_alerts_update(weather_alerts_state_t *state, bool rebuild)
{
    const time_t now = weather_ui_sky_detail(&state->sky, state->snapshot);
    if (rebuild)
    {
        _weather_alerts_render(state, now);
    }
    else if (state->snapshot != NULL && state->snapshot->alerts.meta.available && state->snapshot->alerts.count &&
             (now < state->last_time || (now > 0 && state->last_time <= 0) ||
              (state->next_change && now >= state->next_change)))
    {
        _weather_alerts_update_rows(state, now, false);
    }
    state->last_time = now;
}

static void _weather_alerts_tick(lv_timer_t *timer)
{
    _weather_alerts_update(lv_timer_get_user_data(timer), false);
}

static void _weather_alerts_refresh(weather_alerts_state_t *state)
{
    const bool changed = _weather_alerts_sync(&state->snapshot, NULL);
    _weather_alerts_update(state, changed || state->snapshot == NULL || !state->snapshot->alerts.meta.available);
}

static void _weather_alerts_event(event_bus_msg_id_t msg_id, uint32_t sub_type,
                                  const void *payload, size_t payload_size,
                                  void *user_data)
{
    weather_alerts_state_t *state = user_data;
    if (weather_ui_is_snapshot_event(msg_id, sub_type, payload,
                                     payload_size) &&
            state->page.root != NULL)
    {
        _weather_alerts_refresh(state);
    }
}

static void _weather_alerts_build(weather_alerts_state_t *state)
{
    app_ui_page_create(&state->page, "气象预警", true);
    weather_ui_sky_create(&state->sky, &state->page, false, _weather_alerts_tick, state);
    lv_obj_set_style_pad_row(state->page.content, APP_UI_GAP_TIGHT, 0);
    state->status_label = weather_ui_text_label(state->page.content,
        APP_THEME_FONT_SMALL);
    lv_obj_set_width(state->status_label, LV_PCT(100));
    lv_label_set_long_mode(state->status_label, LV_LABEL_LONG_WRAP);
    state->list = weather_ui_container(state->page.content, LV_SIZE_CONTENT,
                                       LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(state->list, 8, 0);
}

static void _weather_alerts_resume(weather_alerts_state_t *state)
{
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        esp_err_t result = event_bus_subscribe(
                               WEATHER_SERVICE_MSG,
                               WEATHER_SERVICE_MSG_SUB_TYPE_SNAPSHOT,
                               _weather_alerts_event, state,
                               EVENT_BUS_DISPATCH_UI, &state->subscription);
        if (result != ESP_OK)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
            LOG_W("weather subscription failed: %s", esp_err_to_name(result));
        }
    }
    _weather_alerts_refresh(state);
    weather_ui_clock_set_active(&state->sky, true);
}

static esp_err_t _weather_alerts_pause(weather_alerts_state_t *state)
{
    weather_ui_clock_set_active(&state->sky, false);
    esp_err_t result = weather_ui_unsubscribe(&state->subscription);
    weather_ui_release_snapshot(&state->snapshot);
    return result;
}

static void _weather_alerts_mount(
    const app_manager_page_context_t *context)
{
    _weather_alerts_build(context->state);
}

static void _weather_alerts_resume_op(
    const app_manager_page_context_t *context)
{
    _weather_alerts_resume(context->state);
}

static esp_err_t _weather_alerts_pause_op(
    const app_manager_page_context_t *context)
{
    return _weather_alerts_pause(context->state);
}

static void _weather_alerts_unmount(
    const app_manager_page_context_t *context)
{
    weather_alerts_state_t *state = context->state;
    weather_ui_release_snapshot(&state->snapshot);
    weather_ui_page_destroy(&state->sky, &state->page);
    state->status_label = NULL;
    state->list = NULL;
}

static const app_manager_page_ops_t s_weather_alerts_ops =
{
    .mount = _weather_alerts_mount,
    .resume = _weather_alerts_resume_op,
    .pause = _weather_alerts_pause_op,
    .unmount = _weather_alerts_unmount,
};

static lv_obj_t *_weather_alert_detail_section(lv_obj_t *parent,
        const char *title)
{
    lv_obj_t *label = weather_ui_text_label(parent, APP_THEME_FONT_SMALL);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_color(label, lv_color_hex(WEATHER_COLOR_MUTED), 0);
    lv_obj_set_style_pad_top(label, 8, 0);
    lv_obj_set_style_pad_left(label, 4, 0);
    lv_label_set_text(label, title);
    return label;
}

static lv_obj_t *_weather_alert_detail_value(lv_obj_t *parent,
        const char *text)
{
    lv_obj_t *label = weather_ui_text_label(parent, APP_THEME_FONT_BODY);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(label, lv_color_hex(WEATHER_COLOR_TEXT), 0);
    lv_obj_set_style_text_line_space(label, 5, 0);
    lv_label_set_text(label, text);
    return label;
}

static void _weather_alert_detail_update(weather_alert_detail_state_t *state, bool render)
{
    const time_t now = weather_ui_sky_detail(&state->sky, state->snapshot);
    const weather_service_alert_t *alert =
        _weather_alert_find_selected(state->snapshot,
                                     state->selected_alert_key);
    if (render)
    {
        lv_obj_set_hidden(state->details, alert == NULL);
    }
    if (alert == NULL)
    {
        if (!render)
        {
            return;
        }
        const bool missing = state->snapshot == NULL || !state->snapshot->alerts.meta.available;
        app_ui_page_set_title(&state->page, "预警详情");
        weather_ui_status(state->status_label, missing ? "暂时无法获取预警" : "该预警已失效或被撤销",
                          APP_UI_STATUS_WARNING);
        lv_obj_scroll_to_y(state->page.content, 0, LV_ANIM_OFF);
        return;
    }
    const weather_service_dataset_meta_t *meta = &state->snapshot->alerts.meta;
    const apps_weather_alert_window_t window = apps_weather_alert_window(alert, meta, now);
    if (!render && window.phase == state->phase)
    {
        return;
    }
    state->phase = window.phase;
    char status[128];
    snprintf(status, sizeof(status), "%s%s · %s", meta->expired ? "已过期 · " :
             meta->stale ? "缓存 · " : "",
             weather_alert_severity_text(alert->severity),
             _weather_alert_status(alert, state->phase));
    weather_ui_status(state->status_label, status, meta->expired || meta->stale ?
                      APP_UI_STATUS_WARNING : state->phase == APPS_WEATHER_ALERT_ACTIVE ?
                      APP_UI_STATUS_ERROR : APP_UI_STATUS_NEUTRAL);
    if (!render)
    {
        return;
    }
    app_ui_page_set_title(&state->page,
                          alert->title[0] ? alert->title : "气象预警");
    lv_label_set_text(state->type_value,
                      weather_alert_type_text(alert->type_name));
    char period[64];
    _weather_alert_format_period(&alert->starts_at, &alert->ends_at, period,
                                 sizeof(period));
    lv_label_set_text(state->period_value, period);
    /* Both bodies are free prose: let the wrapper place the line breaks so no
     * line opens with a closing mark. */
    char prose[WEATHER_SERVICE_ALERT_TEXT_BYTES + 128U];
    app_ui_set_prose_text(state->description_value,
                          alert->description[0] != '\0' ?
                          alert->description : "暂无说明",
                          prose, sizeof(prose));
    app_ui_set_prose_text(state->instruction_value,
                          alert->instruction[0] != '\0' ?
                          alert->instruction : "暂无建议",
                          prose, sizeof(prose));
    lv_obj_set_hidden(state->truncated_label, !alert->content_truncated);
}

static void _weather_alert_detail_tick(lv_timer_t *timer)
{
    _weather_alert_detail_update(lv_timer_get_user_data(timer), false);
}

static void _weather_alert_detail_refresh(
    weather_alert_detail_state_t *state)
{
    const bool changed = _weather_alerts_sync(&state->snapshot, &state->selected_alert_key);
    _weather_alert_detail_update(state, changed);
}

static void _weather_alert_detail_event(event_bus_msg_id_t msg_id,
                                        uint32_t sub_type,
                                        const void *payload,
                                        size_t payload_size,
                                        void *user_data)
{
    weather_alert_detail_state_t *state = user_data;
    if (weather_ui_is_snapshot_event(msg_id, sub_type, payload,
                                     payload_size) &&
            state->page.root != NULL)
    {
        _weather_alert_detail_refresh(state);
    }
}

static void _weather_alert_title_resized(lv_event_t *event)
{
    lv_obj_t *label = lv_event_get_target_obj(event);
    const lv_font_t *font = app_ui_font(APP_THEME_FONT_HEAD);
    lv_point_t size;
    lv_text_get_size(&size, lv_label_get_text(label), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x > lv_obj_get_content_width(label))
    {
        font = app_ui_font(APP_THEME_FONT_BODY);
    }
    if (font != lv_obj_get_style_text_font(label, 0))
    {
        lv_obj_set_style_text_font(label, font, 0);
    }
}

static void _weather_alert_detail_build(weather_alert_detail_state_t *state)
{
    app_ui_page_create_task(&state->page, "预警详情", APP_UI_PAGE_SELECTION);
    lv_obj_add_event_cb(state->page.title, _weather_alert_title_resized, LV_EVENT_SIZE_CHANGED, NULL);
    weather_ui_sky_create(&state->sky, &state->page, false, _weather_alert_detail_tick, state);
    lv_obj_set_style_pad_row(state->page.content, 4, 0);
    state->status_label = weather_ui_text_label(state->page.content,
        APP_THEME_FONT_SMALL);
    lv_obj_set_width(state->status_label, LV_PCT(100));
    lv_label_set_long_mode(state->status_label, LV_LABEL_LONG_WRAP);
    lv_obj_t *details = weather_ui_container(state->page.content, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(details, 4, 0);
    state->details = details;
    _weather_alert_detail_section(details, "有效时段");
    state->period_value = _weather_alert_detail_value(details, "--");
    state->truncated_label = weather_ui_caption(details, "内容已截断", WEATHER_COLOR_SUN);
    lv_obj_t *advice = weather_ui_surface(details, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(advice, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(advice, 4, 0);
    lv_obj_set_flex_flow(advice, LV_FLEX_FLOW_COLUMN);
    weather_ui_caption(advice, "防护建议", WEATHER_COLOR_MUTED);
    state->instruction_value = _weather_alert_detail_value(advice, "暂无建议");
    _weather_alert_detail_section(details, "预警说明");
    state->description_value = _weather_alert_detail_value(details, "暂无说明");
    _weather_alert_detail_section(details, "类型");
    state->type_value = _weather_alert_detail_value(details, "--");
}

static void _weather_alert_detail_resume(weather_alert_detail_state_t *state)
{
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        esp_err_t result = event_bus_subscribe(
                               WEATHER_SERVICE_MSG,
                               WEATHER_SERVICE_MSG_SUB_TYPE_SNAPSHOT,
                               _weather_alert_detail_event, state,
                               EVENT_BUS_DISPATCH_UI, &state->subscription);
        if (result != ESP_OK)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
            LOG_W("weather subscription failed: %s", esp_err_to_name(result));
        }
    }
    _weather_alert_detail_refresh(state);
    weather_ui_clock_set_active(&state->sky, true);
}

static esp_err_t _weather_alert_detail_pause(
    weather_alert_detail_state_t *state)
{
    weather_ui_clock_set_active(&state->sky, false);
    esp_err_t result = weather_ui_unsubscribe(&state->subscription);
    weather_ui_release_snapshot(&state->snapshot);
    return result;
}

static void _weather_alert_detail_apply_arguments(
    weather_alert_detail_state_t *state,
    const app_manager_typed_blob_t *arguments)
{
    weather_alert_arguments_t decoded = {0};
    if (arguments != NULL &&
            arguments->version == APP_MANAGER_TYPED_BLOB_VERSION &&
            arguments->type == WEATHER_ARGUMENT_ALERT_KEY &&
            arguments->size == sizeof(decoded))
    {
        memcpy(&decoded, arguments->payload, sizeof(decoded));
    }
    state->selected_alert_key = decoded.alert_key;
}

static void _weather_alert_detail_start(
    const app_manager_page_context_t *context)
{
    weather_alert_detail_state_t *state = context->state;
    _weather_alert_detail_apply_arguments(state, context->arguments);
}

static void _weather_alert_detail_mount(
    const app_manager_page_context_t *context)
{
    _weather_alert_detail_build(context->state);
}

static void _weather_alert_detail_resume_op(
    const app_manager_page_context_t *context)
{
    _weather_alert_detail_resume(context->state);
}

static esp_err_t _weather_alert_detail_pause_op(
    const app_manager_page_context_t *context)
{
    return _weather_alert_detail_pause(context->state);
}

static void _weather_alert_detail_unmount(
    const app_manager_page_context_t *context)
{
    weather_alert_detail_state_t *state = context->state;
    weather_ui_release_snapshot(&state->snapshot);
    weather_ui_page_destroy(&state->sky, &state->page);
    state->status_label = NULL;
    state->type_value = NULL;
    state->details = NULL;
    state->period_value = NULL;
    state->description_value = NULL;
    state->instruction_value = NULL;
    state->truncated_label = NULL;
}

static void _weather_alert_detail_new_intent(
    const app_manager_page_context_t *context)
{
    weather_alert_detail_state_t *state = context->state;
    _weather_alert_detail_apply_arguments(state, context->arguments);
    if (state->page.root != NULL)
    {
        lv_obj_scroll_to_y(state->page.content, 0, LV_ANIM_OFF);
        _weather_alert_detail_update(state, true);
    }
}

static const app_manager_page_ops_t s_weather_alert_detail_ops =
{
    .start = _weather_alert_detail_start,
    .mount = _weather_alert_detail_mount,
    .resume = _weather_alert_detail_resume_op,
    .pause = _weather_alert_detail_pause_op,
    .unmount = _weather_alert_detail_unmount,
    .new_intent = _weather_alert_detail_new_intent,
};

const app_manager_page_definition_t weather_alerts_page_definition =
{
    .ops = &s_weather_alerts_ops,
    .memory_size = sizeof(weather_alerts_state_t),
};

const app_manager_page_definition_t weather_alert_detail_page_definition =
{
    .ops = &s_weather_alert_detail_ops,
    .memory_size = sizeof(weather_alert_detail_state_t),
};
