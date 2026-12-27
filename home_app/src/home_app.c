#define DBG_TAG "home_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "chore_service.h"
#include "event_bus.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "home_face.h"
#include "home_shortcuts_page.h"
#include "home_styles_page.h"
#include "power_service.h"
#include "time_service.h"
#include "weather_service.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct home_page_state
{
    home_face_t face;
    home_style_session_t style;
    bool rebuild;
    lv_timer_t *tick;
    lv_timer_t *swim;
    event_bus_sub_handle_t power;
    event_bus_sub_handle_t weather;
    event_bus_sub_handle_t quality;
    time_t now;
    time_t next_weather;
} home_page_state_t;

_Static_assert(sizeof(home_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Home face exceeds the page arena slot");

/* Home's root starts before any subpage and owns the selection across mounts.
 * Only the UI worker accesses this link, never the storage worker. */
static home_page_state_t *s_home;
static atomic_flag s_editing = ATOMIC_FLAG_INIT;
static atomic_bool s_reload;

static void _home_unmount(const app_manager_page_context_t *context);
static bool _home_rebuild(home_page_state_t *state);

#define HOME_RING_ANIM_MS 250
/* A forward jump beyond ten seconds means a clock correction, not a tick. */
#define HOME_RING_MAX_STEP 60

static void _home_ring_apply(void *var, int32_t value)
{
    home_face_t *face = var;
    face->ring_angle = value % 360;
    lv_arc_set_angles(face->dial.ring, 0, (lv_value_precise_t)face->ring_angle);
}

static void _home_ring_drain_apply(void *var, int32_t value)
{
    home_face_t *face = var;
    lv_arc_set_angles(face->dial.ring, 0, (lv_value_precise_t)value);
}

static void _home_ring_snap(home_face_t *face, int32_t angle)
{
    (void)lv_anim_delete(face, NULL);
    face->ring_angle = angle;
    lv_arc_set_angles(face->dial.ring, 0, (lv_value_precise_t)angle);
}

static void _home_ring_clear(home_face_t *face)
{
    (void)lv_anim_delete(face, NULL);
    face->ring_angle = -1;
    lv_arc_set_angles(face->dial.ring, 0, 0);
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
        home_aquarium_clock(&face->tank, "--:--", -1);
        if (face->dial.ring != NULL)
        {
            app_ui_label_set_text_if(face->seconds, "--");
            _home_ring_clear(face);
            home_face_set_hour(face, -1);
        }
        app_ui_label_set_text_if(face->date, "日期未知");
        app_ui_label_set_text_if(face->quality, "时间不可用");
        lv_obj_set_hidden(face->quality, false);
        return -1;
    }
    char text[48];
    strftime(text, sizeof(text), "%H:%M", &local);
    app_ui_label_set_text_if(face->time, text);
    home_aquarium_clock(&face->tank, text, local.tm_hour);
    if (face->dial.ring != NULL)
    {
        home_face_set_hour(face, local.tm_hour);
        strftime(text, sizeof(text), "%S", &local);
        app_ui_label_set_text_if(face->seconds, text);
        _home_ring_advance(face, local.tm_sec);
    }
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
    home_page_state_t *state = lv_timer_get_user_data(timer);
    if (_home_rebuild(state) || state->rebuild)
    {
        return;
    }
    home_face_t *face = &state->face;
    if (face->readouts != NULL)
    {
        const bool loading = home_photo_refresh(&face->photo, state->style.prefs.wallpaper);
        home_photo_cache(&face->photo, &state->style.wallpaper);
        lv_timer_set_period(timer, loading ? 50 : 1000);
        if (lv_obj_is_hidden(face->readouts) &&
                lv_tick_get() - face->hidden_at >= 5000U)
        {
            lv_obj_set_hidden(face->readouts, false);
            lv_obj_set_hidden(face->photo.shade, false);
        }
    }
    _home_update(state, false);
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

bool home_style_try_edit(void)
{
    return !atomic_flag_test_and_set(&s_editing);
}

void home_style_end_edit(void)
{
    atomic_flag_clear(&s_editing);
}

home_style_session_t *home_style_session_get(void)
{
    home_style_session_t *style = &s_home->style;
    if (atomic_exchange(&s_reload, false))
    {
        photo_service_release(&style->wallpaper);
        style->loaded = false;
        s_home->rebuild = s_home->face.root != NULL;
    }
    if (!style->loaded)
    {
        style->loaded = home_style_load(&style->prefs) == ESP_OK;
    }
    return style;
}

static void _home_start(const app_manager_page_context_t *context)
{
    s_home = context->state;
}

static void _home_mount(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    home_style_session_t *style = home_style_session_get();
    state->rebuild = false;
    state->face.photo.current = photo_service_retain(style->wallpaper);
    home_face_create(&state->face, context->screen, style->prefs.style);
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
    if (state->rebuild || atomic_load(&s_reload))
    {
        _home_unmount(context);
        _home_mount(context);
    }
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
    if (face->readouts != NULL && state->tick != NULL)
    {
        lv_timer_ready(state->tick);
    }
    if (face->tank.image != NULL && state->swim == NULL)
    {
        state->swim = lv_timer_create(home_aquarium_tick, HOME_SWIM_MS, &face->tank);
    }
}

static esp_err_t _home_pause(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    (void)lv_anim_delete(&state->face, NULL);
    state->face.ring_angle = -1;
    if (state->swim != NULL)
    {
        lv_timer_delete(state->swim);
        state->swim = NULL;
    }
    home_photo_pause(&state->face.photo);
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
    home_aquarium_release(&state->face.tank);
    home_photo_unmount(&state->face.photo);
    photo_service_release(&state->face.photo.current);
    memset(&state->face, 0, sizeof(state->face));
}

static esp_err_t _home_stop(const app_manager_page_context_t *context)
{
    home_page_state_t *state = context->state;
    photo_service_release(&state->style.wallpaper);
    s_home = NULL;
    return ESP_OK;
}

/* Rebuild only Home's own widgets, keeping the page and navigation stack intact.
 * A paused or transitioning page consumes the selection on resume or next tick. */
static bool _home_rebuild(home_page_state_t *state)
{
    if ((!state->rebuild && !atomic_load(&s_reload)) || state->face.root == NULL ||
            app_manager_is_transitioning() ||
            !app_page_is_actived(APP_MANAGER_ID_HOME, APP_MANAGER_ID_HOME_ROOT))
    {
        return false;
    }
    const app_manager_page_context_t context =
    {
        .state = state, .screen = lv_obj_get_parent(state->face.root),
    };
    (void)_home_pause(&context);
    _home_resume(&context);
    return true;
}

static esp_err_t _home_publish_wallpaper(void *arg)
{
    home_style_session_t *selection = arg;
    if (s_home != NULL)
    {
        photo_service_release(&s_home->style.wallpaper);
        s_home->style = *selection;
        selection->wallpaper = NULL;
        s_home->rebuild = s_home->face.root != NULL;
        (void)_home_rebuild(s_home);
    }
    return ESP_OK;
}

/* The stream worker can have a PSRAM stack. Only the internal-stack chore
 * worker may touch flash here. A pending job can outlive a standby timeout. */
typedef struct home_wallpaper_io
{
    home_style_prefs_t prefs;
    bool write;
    esp_err_t result;
    atomic_int state;
} home_wallpaper_io_t;

enum
{
    HOME_IO_QUEUED, HOME_IO_STARTED, HOME_IO_DONE, HOME_IO_ABANDONED
};

static void _home_wallpaper_io_run(const chore_service_cancel_token_t *cancel, void *arg)
{
    home_wallpaper_io_t *io = arg;
    int queued = HOME_IO_QUEUED;
    if (!chore_service_cancel_pending(cancel) &&
            atomic_compare_exchange_strong(&io->state, &queued, HOME_IO_STARTED))
    {
        io->result = io->write ? home_style_save(&io->prefs) : home_style_load(&io->prefs);
    }
}

static void _home_wallpaper_io_done(void *arg)
{
    home_wallpaper_io_t *io = arg;
    if (atomic_exchange(&io->state, HOME_IO_DONE) == HOME_IO_ABANDONED)
    {
        free(io);
    }
}

static esp_err_t _home_wallpaper_io(home_style_prefs_t *prefs, bool write)
{
    home_wallpaper_io_t *io = calloc(1, sizeof(*io));
    if (!io)
    {
        return ESP_ERR_NO_MEM;
    }
    atomic_init(&io->state, HOME_IO_QUEUED);
    io->write = write;
    io->result = ESP_ERR_INVALID_STATE;
    if (write)
    {
        io->prefs = *prefs;
    }
    const chore_service_job_t job =
    {
        .run = _home_wallpaper_io_run, .release = _home_wallpaper_io_done, .arg = io,
    };
    chore_service_handle_t handle;
    esp_err_t err = chore_service_submit(&job, &handle);
    if (err == ESP_OK)
    {
        const TickType_t start = xTaskGetTickCount();
        while (atomic_load(&io->state) != HOME_IO_DONE)
        {
            int queued = HOME_IO_QUEUED;
            if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(1000U) &&
                    atomic_compare_exchange_strong(&io->state, &queued, HOME_IO_ABANDONED))
            {
                return ESP_ERR_TIMEOUT;
            }
            vTaskDelay(1);
        }
        err = io->result;
        if (err == ESP_OK && !write)
        {
            *prefs = io->prefs;
        }
    }
    free(io);
    return err;
}

esp_err_t home_wallpaper_get(bool *active, char filename[HOME_WALLPAPER_BYTES])
{
    if (active == NULL || filename == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    home_style_prefs_t prefs;
    const esp_err_t err = _home_wallpaper_io(&prefs, false);
    if (err == ESP_OK)
    {
        *active = prefs.style == HOME_STYLE_PHOTO;
        memcpy(filename, prefs.wallpaper, sizeof(prefs.wallpaper));
    }
    return err;
}

static esp_err_t _home_load_wallpaper(photo_job_t **job, const char *name, uint32_t generation,
                                      uint32_t revision, uint16_t width, uint16_t height)
{
    const TickType_t start = xTaskGetTickCount();
    do
    {
        if (*job == NULL)
        {
            esp_err_t err = photo_service_load_exact(job, name, generation, revision, width, height);
            if (err != ESP_OK && err != ESP_ERR_TIMEOUT)
            {
                return err;
            }
        }
        const photo_result_t *result = photo_service_poll(*job);
        if (result != NULL)
        {
            return result->error;
        }
        vTaskDelay(1);
    }
    while (xTaskGetTickCount() - start < pdMS_TO_TICKS(4000U));
    return ESP_ERR_TIMEOUT;
}

esp_err_t home_wallpaper_set(const char *filename, uint32_t generation, uint32_t revision,
                             uint16_t width, uint16_t height)
{
    if (filename == NULL || strlen(filename) >= HOME_WALLPAPER_BYTES)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!home_style_try_edit())
    {
        return ESP_ERR_INVALID_STATE;
    }
    home_style_session_t selection = {.prefs.style = HOME_STYLE_PHOTO, .loaded = true};
    strcpy(selection.prefs.wallpaper, filename);
    esp_err_t err = ESP_OK;
    if (filename[0])
    {
        err = _home_load_wallpaper(&selection.wallpaper, filename, generation, revision,
                                   width, height);
    }
    if (err == ESP_OK)
    {
        err = _home_wallpaper_io(&selection.prefs, true);
    }
    if (err == ESP_OK)
    {
        /* A sleeping dispatcher may miss this handoff. NVS is authoritative
         * and the next mount, resume or foreground tick will reload it. */
        atomic_store(&s_reload, false);
        if (app_manager_ui_call(_home_publish_wallpaper, &selection, 500U) != ESP_OK)
        {
            atomic_store(&s_reload, true);
        }
    }
    photo_service_release(&selection.wallpaper);
    home_style_end_edit();
    return err;
}

static const app_manager_page_ops_t s_home_ops =
{
    .start = _home_start,
    .mount = _home_mount, .resume = _home_resume, .pause = _home_pause, .unmount = _home_unmount,
    .stop = _home_stop,
};

static const app_manager_page_definition_t s_home_root_definition =
{
    .ops = &s_home_ops, .memory_size = sizeof(home_page_state_t),
};

static const app_manager_page_route_t s_home_routes[] =
{
    {.page_id = APP_MANAGER_ID_HOME_ROOT, .definition = &s_home_root_definition},
    {.page_id = HOME_STYLES_PAGE_ID, .definition = &home_styles_page_definition},
    {.page_id = HOME_QUICK_PAGE_ID, .definition = &home_quick_page_definition},
    {.page_id = HOME_SHORTCUTS_PAGE_ID, .definition = &home_shortcuts_page_definition},
};

APP_MANAGER_APP_EXPORT_META(home, APP_IMAGE_HOME_ICON, "主页", APP_MANAGER_ID_HOME,
                            "root", APP_MANAGER_APP_FLAG_PINNED, s_home_routes,
                            1U, "今日概览");
