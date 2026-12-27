#define DBG_TAG "home_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "event_bus.h"
#include "home_face.h"
#include "home_shortcuts_page.h"
#include "power_service.h"
#include "time_service.h"
#include "weather_service.h"

#include <stdio.h>
#include <string.h>

typedef struct home_page_state
{
    home_face_t face;
    lv_timer_t *tick;
    event_bus_sub_handle_t power;
    event_bus_sub_handle_t weather;
    event_bus_sub_handle_t quality;
    time_t now;
    time_t next_weather;
} home_page_state_t;

_Static_assert(sizeof(home_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Home face exceeds the page arena slot");

#define HOME_RING_ANIM_MS 250
/* A forward jump beyond ten seconds means a clock correction, not a tick. */
#define HOME_RING_MAX_STEP 60

static void _home_ring_apply(void *var, int32_t value)
{
    home_face_t *face = var;
    face->ring_angle = value % 360;
    lv_arc_set_angles(face->ring, 0, (lv_value_precise_t)face->ring_angle);
}

static void _home_ring_drain_apply(void *var, int32_t value)
{
    home_face_t *face = var;
    lv_arc_set_angles(face->ring, 0, (lv_value_precise_t)value);
}

static void _home_ring_snap(home_face_t *face, int32_t angle)
{
    (void)lv_anim_delete(face, NULL);
    face->ring_angle = angle;
    lv_arc_set_angles(face->ring, 0, (lv_value_precise_t)angle);
}

static void _home_ring_clear(home_face_t *face)
{
    (void)lv_anim_delete(face, NULL);
    face->ring_angle = -1;
    lv_arc_set_angles(face->ring, 0, 0);
}

static void _home_ring_drain(home_face_t *face)
{
    (void)lv_anim_delete(face, NULL);
    const int32_t from = face->ring_angle;
    /* The logical second is already zero, so a same-second refresh leaves the
     * drain alone instead of snapping it away. */
    face->ring_angle = 0;
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, face);
    lv_anim_set_values(&animation, from, 0);
    lv_anim_set_duration(&animation, HOME_RING_ANIM_MS);
    lv_anim_set_path_cb(&animation, lv_anim_path_linear);
    lv_anim_set_exec_cb(&animation, _home_ring_drain_apply);
    (void)lv_anim_start(&animation);
}

static void _home_ring_advance(home_face_t *face, int second)
{
    const int32_t target = second * 6;
    if (face->ring_angle < 0)
    {
        _home_ring_snap(face, target);
        return;
    }
    const int32_t step = (target - face->ring_angle + 360) % 360;
    if (step == 0)
    {
        return;
    }
    if (step > HOME_RING_MAX_STEP)
    {
        _home_ring_snap(face, target);
        return;
    }
    if (target == 0)
    {
        _home_ring_drain(face);
        return;
    }
    (void)lv_anim_delete(face, NULL);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, face);
    lv_anim_set_values(&animation, face->ring_angle, face->ring_angle + step);
    lv_anim_set_duration(&animation, HOME_RING_ANIM_MS);
    lv_anim_set_path_cb(&animation, lv_anim_path_linear);
    lv_anim_set_exec_cb(&animation, _home_ring_apply);
    (void)lv_anim_start(&animation);
}

static time_t _home_clock(home_face_t *face)
{
    static const char *const weekdays[] = {"日", "一", "二", "三", "四", "五", "六"};
    struct tm local;
    if (time_service_get_local(&local) != ESP_OK)
    {
        app_ui_label_set_text_if(face->time, "--:--");
        app_ui_label_set_text_if(face->seconds, "--");
        _home_ring_clear(face);
        home_face_set_hour(face, -1);
        app_ui_label_set_text_if(face->date, "日期未知");
        app_ui_label_set_text_if(face->quality, "时间不可用");
        lv_obj_set_hidden(face->quality, false);
        return -1;
    }
    home_face_set_hour(face, local.tm_hour);
    char text[48];
    strftime(text, sizeof(text), "%H:%M", &local);
    app_ui_label_set_text_if(face->time, text);
    strftime(text, sizeof(text), "%S", &local);
    app_ui_label_set_text_if(face->seconds, text);
    _home_ring_advance(face, local.tm_sec);
    snprintf(text, sizeof(text), "%d月%d日  周%s", local.tm_mon + 1, local.tm_mday,
             weekdays[local.tm_wday >= 0 && local.tm_wday < 7 ? local.tm_wday : 0]);
    app_ui_label_set_text_if(face->date, text);
    const bool uncalibrated = time_service_get_quality() == TIME_SERVICE_QUALITY_INVALID;
    app_ui_label_set_text_if(face->quality, uncalibrated ? "时间未校准" : "");
    lv_obj_set_hidden(face->quality, !uncalibrated);
    return mktime(&local);
}

static void _home_power(home_face_t *face, const power_service_snapshot_t *power)
{
    static const char *const levels[] =
    {
        LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2,
        LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL,
    };
    char text[24] = "--";
    const char *icon = "";
    if (power != NULL && power->valid)
    {
        const int percent = power->info.battery_percent;
        if (percent >= 0)
        {
            snprintf(text, sizeof(text), "%d%%", percent);
            icon = levels[percent >= 90 ? 4 : (percent + 10) / 25];
        }
        else if (power->info.battery_voltage_mv > 0)
        {
            snprintf(text, sizeof(text), "%.1fV", power->info.battery_voltage_mv / 1000.0);
        }
        if (power->info.is_charging)
        {
            icon = LV_SYMBOL_CHARGE;
        }
    }
    app_ui_label_set_text_if(face->charge, icon);
    lv_obj_set_hidden(face->charge, !icon[0]);
    app_ui_label_set_text_if(face->battery, text);
}

static void _home_update(home_page_state_t *state, bool refresh)
{
    const time_t now = _home_clock(&state->face);
    if (state->face.weather != NULL && (refresh || now < state->now ||
                                        (state->now <= 0 && now > 0) ||
                                        (state->next_weather > 0 && now >= state->next_weather)))
    {
        state->next_weather = home_weather_refresh(&state->face, now);
    }
    state->now = now;
}

static void _home_tick(lv_timer_t *timer)
{
    _home_update(lv_timer_get_user_data(timer), false);
}

static void _home_event(event_bus_msg_id_t id, uint32_t subtype, const void *payload,
                        size_t size, void *user_data)
{
    (void)subtype;
    home_page_state_t *state = user_data;
    if (id == POWER_SERVICE_MSG && payload != NULL && size == sizeof(power_service_snapshot_t))
    {
        power_service_snapshot_t power;
        memcpy(&power, payload, sizeof(power));
        _home_power(&state->face, &power);
    }
    else if (id == WEATHER_SERVICE_MSG || id == TIME_SERVICE_MSG)
    {
        _home_update(state, true);
    }
}

static void _home_mount(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    home_face_create(&state->face, context->screen);
}

static void _home_subscribe(event_bus_sub_handle_t *handle, event_bus_msg_id_t id,
                            uint32_t subtype, home_page_state_t *state)
{
    if (*handle == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        esp_err_t result = event_bus_subscribe(id, subtype, _home_event, state,
                                               EVENT_BUS_DISPATCH_UI, handle);
        if (result != ESP_OK)
        {
            LOG_W("home subscribe: %s", esp_err_to_name(result));
        }
    }
}

static void _home_resume(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    home_face_t *face = &state->face;
    if (face->root == NULL)
    {
        return;
    }
    _home_subscribe(&state->power, POWER_SERVICE_MSG, POWER_SERVICE_MSG_SUB_TYPE_SNAPSHOT_UPDATE, state);
    _home_subscribe(&state->quality, TIME_SERVICE_MSG, TIME_SERVICE_MSG_SUB_TYPE_QUALITY, state);
    if (face->weather != NULL)
    {
        _home_subscribe(&state->weather, WEATHER_SERVICE_MSG, WEATHER_SERVICE_MSG_SUB_TYPE_SNAPSHOT, state);
    }
    power_service_snapshot_t power;
    _home_power(face, power_service_get_snapshot(&power) == ESP_OK ? &power : NULL);
    _home_update(state, true);
    if (state->tick == NULL)
    {
        state->tick = lv_timer_create(_home_tick, 1000, state);
    }
}

static esp_err_t _home_pause(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    (void)lv_anim_delete(&state->face, NULL);
    state->face.ring_angle = -1;
    if (state->tick != NULL)
    {
        lv_timer_delete(state->tick);
        state->tick = NULL;
    }
    esp_err_t first = ESP_OK;
    event_bus_sub_handle_t *handles[] = {&state->weather, &state->quality, &state->power};
    for (size_t index = 0; index < sizeof(handles) / sizeof(handles[0]); ++index)
    {
        if (*handles[index] == EVENT_BUS_SUB_HANDLE_INVALID)
        {
            continue;
        }
        esp_err_t result = event_bus_unsubscribe(*handles[index]);
        if (result == ESP_OK || result == ESP_ERR_NOT_FOUND)
        {
            *handles[index] = EVENT_BUS_SUB_HANDLE_INVALID;
        }
        else if (first == ESP_OK)
        {
            first = result;
        }
    }
    return first;
}

static void _home_unmount(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    (void)lv_anim_delete(&state->face, NULL);
    if (state->face.root != NULL)
    {
        lv_obj_delete(state->face.root);
    }
    memset(&state->face, 0, sizeof(state->face));
}

static const app_manager_page_ops_t s_home_ops =
{
    .mount = _home_mount, .resume = _home_resume, .pause = _home_pause, .unmount = _home_unmount,
};

static const app_manager_page_definition_t s_home_root_definition =
{
    .ops = &s_home_ops, .memory_size = sizeof(home_page_state_t),
};

static const app_manager_page_route_t s_home_routes[] =
{
    {.page_id = APP_MANAGER_ID_HOME_ROOT, .definition = &s_home_root_definition},
    {.page_id = HOME_QUICK_PAGE_ID, .definition = &home_quick_page_definition},
    {.page_id = HOME_SHORTCUTS_PAGE_ID, .definition = &home_shortcuts_page_definition},
};

APP_MANAGER_APP_EXPORT_META(home, APP_IMAGE_HOME_ICON, "主页", APP_MANAGER_ID_HOME,
                            "root", APP_MANAGER_APP_FLAG_PINNED, s_home_routes,
                            1U, "今日概览");
