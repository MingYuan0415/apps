#define DBG_TAG "settings_app"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "audio_service.h"
#include "file_service.h"
#include "settings_factory_reset_page.h"

#include "esp_app_desc.h"
#include "event_bus.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdlib.h>

typedef struct settings_root_state
{
    app_ui_page_t page;
    lv_obj_t *display_pill;
    lv_obj_t *sound_pill;
    lv_obj_t *wifi_pill;
    lv_obj_t *bluetooth_pill;
    lv_obj_t *device_pill;
} settings_root_state_t;

typedef struct settings_about_state
{
    app_ui_page_t page;
    uint32_t last_tap_ms;
    uint8_t tap_count;
} settings_about_state_t;

typedef struct settings_info_state
{
    app_ui_page_t page;
    lv_obj_t *time_value;
    lv_obj_t *date_value;
    lv_obj_t *source_pill;
    lv_timer_t *refresh_timer;
} settings_info_state_t;

_Static_assert(sizeof(settings_root_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Settings root state exceeds the lifecycle arena slot");
_Static_assert(sizeof(settings_about_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Settings about state exceeds the lifecycle arena slot");
_Static_assert(sizeof(settings_info_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Settings info state exceeds the lifecycle arena slot");

const char *settings_ui_screen_timeout_text(int32_t timeout_ms)
{
    switch (timeout_ms)
    {
    case 30000:
        return "30 秒";
    case 60000:
        return "1 分钟";
    case 300000:
        return "5 分钟";
    case -1:
        return "从不";
    default:
        return "自定义";
    }
}

const char *settings_ui_standby_timeout_text(int32_t timeout_ms)
{
    switch (timeout_ms)
    {
    case 5000:
        return "5 秒";
    case 30000:
        return "30 秒";
    case -1:
        return "从不";
    default:
        return "自定义";
    }
}

static void _settings_open_page_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    app_ui_request_open_page(APP_MANAGER_ID_SETTINGS,
                             (const char *)lv_event_get_user_data(event));
}

static void _settings_open_setup_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        app_ui_request_run(APP_MANAGER_ID_SETUP);
    }
}

static void _settings_root_render(settings_root_state_t *state)
{
    char text[96];
    const uint8_t brightness = app_manager_screen_get_brightness();
    /* Keep the index pill to one short readout; the full timeout set lives on
     * the display page. */
    (void)snprintf(text, sizeof(text), "%u%%",
                   (unsigned)(((unsigned)brightness * 100U + 127U) / 255U));
    app_ui_pill_set(state->display_pill, text, APP_UI_STATUS_NEUTRAL);

    uint8_t volume = 0U;
    bool muted = false;
    app_ui_status_t sound_status = APP_UI_STATUS_NEUTRAL;
    if (audio_service_get_volume(&volume) != ESP_OK || volume > 100U)
    {
        (void)snprintf(text, sizeof(text), "不可用");
        sound_status = APP_UI_STATUS_ERROR;
    }
    else if (audio_service_get_mute(&muted) == ESP_OK && muted)
    {
        (void)snprintf(text, sizeof(text), "静音");
        sound_status = APP_UI_STATUS_WARNING;
    }
    else
    {
        (void)snprintf(text, sizeof(text), "%u%%", (unsigned)volume);
    }
    app_ui_pill_set(state->sound_pill, text, sound_status);

    const char *wifi = "未连接";
    app_ui_status_t wifi_status = APP_UI_STATUS_NEUTRAL;
    connectivity_manager_status_snapshot_t wifi_snapshot;
    if (connectivity_manager_get_status(&wifi_snapshot) != ESP_OK)
    {
        wifi = "不可用";
        wifi_status = APP_UI_STATUS_ERROR;
    }
    else if (!wifi_snapshot.available)
    {
        /* The service is not initialized yet; keep the hub's historical
         * "not connected" wording and leave the failure detail to Wi-Fi. */
        wifi = "未连接";
    }
    else if (wifi_snapshot.manual_hold)
    {
        wifi = "已关闭";
    }
    else if (wifi_snapshot.state == CONNECTIVITY_MANAGER_STATE_IP_READY)
    {
        wifi = "已连接";
        wifi_status = APP_UI_STATUS_SUCCESS;
    }
    else if (wifi_snapshot.state == CONNECTIVITY_MANAGER_STATE_CONNECTING ||
             wifi_snapshot.state == CONNECTIVITY_MANAGER_STATE_WAITING_IP)
    {
        wifi = "连接中";
        wifi_status = APP_UI_STATUS_ACCENT;
    }
    else if (wifi_snapshot.failure != CONNECTIVITY_MANAGER_FAILURE_NONE)
    {
        wifi = "连接失败";
        wifi_status = APP_UI_STATUS_WARNING;
    }
    app_ui_pill_set(state->wifi_pill, wifi, wifi_status);

    const char *bt = "不可用";
    app_ui_status_t bt_status = APP_UI_STATUS_ERROR;
    device_link_service_status_t bluetooth;
    if (device_link_service_get_status(&bluetooth) == ESP_OK)
    {
        if (!bluetooth.available)
        {
            bt = "不可用";
            bt_status = APP_UI_STATUS_ERROR;
        }
        else
        {
            bt_status = APP_UI_STATUS_NEUTRAL;
            if (bluetooth.transitioning)
            {
                bt = "切换中";
                bt_status = APP_UI_STATUS_ACCENT;
            }
            else if (bluetooth.policy_error != ESP_OK)
            {
                bt = "切换失败";
                bt_status = APP_UI_STATUS_ERROR;
            }
            else if (!bluetooth.enabled)
            {
                bt = "已关闭";
            }
            else if (bluetooth.bound)
            {
                bt = "已绑定";
                bt_status = APP_UI_STATUS_SUCCESS;
            }
            else if (bluetooth.active || bluetooth.pending_confirmation)
            {
                bt = "配对中";
                bt_status = APP_UI_STATUS_ACCENT;
            }
            else
            {
                bt = "未绑定";
            }
        }
    }
    app_ui_pill_set(state->bluetooth_pill, bt, bt_status);

    file_service_snapshot_t files;
    const char *storage = "未知";
    if (file_service_get_snapshot(&files) == ESP_OK)
    {
        storage = files.volume == FILE_SERVICE_VOLUME_READY ? "已挂载" :
                  (files.volume == FILE_SERVICE_VOLUME_BUSY ? "使用中" :
                   "未挂载");
    }
    power_service_snapshot_t power;
    if (power_service_get_snapshot(&power) == ESP_OK && power.valid &&
            power.info.battery_percent >= 0)
    {
        (void)snprintf(text, sizeof(text), "%d%%",
                       (int)power.info.battery_percent);
    }
    else
    {
        (void)snprintf(text, sizeof(text), "SD %s", storage);
    }
    app_ui_pill_set(state->device_pill, text, APP_UI_STATUS_NEUTRAL);
}

static void _settings_root_mount(const app_manager_page_context_t *context)
{
    settings_root_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "系统设置", true);
    lv_obj_t *root = state->page.content;
    lv_obj_set_scroll_dir(root, LV_DIR_NONE);
    lv_obj_set_scrollable(root, false);
    lv_obj_set_scrollbar_mode(root, LV_SCROLLBAR_MODE_OFF);
    /* Seven 52 px rows + the 4 px group inset fit the 384 px content area. */
    lv_obj_set_style_pad_top(root, 0, 0);
    lv_obj_set_style_pad_bottom(root, 0, 0);

    lv_obj_t *group = app_ui_group_create(root);
    (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_BRIGHTNESS,
                                           LV_SYMBOL_EYE_OPEN, "显示与电源",
                                           &state->display_pill,
                                           APP_UI_STATUS_NEUTRAL,
                                           _settings_open_page_event,
                                           (void *)SETTINGS_PAGE_DISPLAY);
    (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_VOLUME,
                                           LV_SYMBOL_VOLUME_MAX, "声音",
                                           &state->sound_pill,
                                           APP_UI_STATUS_NEUTRAL,
                                           _settings_open_page_event,
                                           (void *)SETTINGS_PAGE_SOUND);
    (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_WIFI,
                                           LV_SYMBOL_WIFI, "Wi-Fi",
                                           &state->wifi_pill,
                                           APP_UI_STATUS_NEUTRAL,
                                           _settings_open_page_event,
                                           (void *)SETTINGS_PAGE_WIFI);
    (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_BLUETOOTH,
                                           LV_SYMBOL_BLUETOOTH, "蓝牙",
                                           &state->bluetooth_pill,
                                           APP_UI_STATUS_NEUTRAL,
                                           _settings_open_page_event,
                                           (void *)SETTINGS_PAGE_BLUETOOTH);
    if (app_manager_builtin_has_app(APP_MANAGER_ID_SETUP))
    {
        (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_WIFI,
                                               LV_SYMBOL_WIFI, "连接向导",
                                               NULL, APP_UI_STATUS_NEUTRAL,
                                               _settings_open_setup_event, NULL);
    }
    (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_POWER,
                                           LV_SYMBOL_POWER, "设备状态",
                                           &state->device_pill,
                                           APP_UI_STATUS_NEUTRAL,
                                           _settings_open_page_event,
                                           (void *)SETTINGS_PAGE_DEVICE);
    (void)settings_ui_add_status_index_row(group, APP_IMAGE_UI_FILE,
                                           LV_SYMBOL_LIST, "关于与维护",
                                           NULL, APP_UI_STATUS_NEUTRAL,
                                           _settings_open_page_event,
                                           (void *)SETTINGS_PAGE_ABOUT);
    _settings_root_render(state);
}

static void _settings_root_resume(const app_manager_page_context_t *context)
{
    _settings_root_render(context->state);
}

static void _settings_root_unmount(const app_manager_page_context_t *context)
{
    settings_root_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
    state->display_pill = NULL;
    state->sound_pill = NULL;
    state->wifi_pill = NULL;
    state->bluetooth_pill = NULL;
    state->device_pill = NULL;
}

static void _settings_info_refresh(settings_info_state_t *state)
{
    const time_service_quality_t quality = time_service_get_quality();
    struct tm local_time;
    char text[64];
    const char *quality_text = quality == TIME_SERVICE_QUALITY_NTP ? "网络校时" :
                               (quality == TIME_SERVICE_QUALITY_RTC ? "RTC" :
                                (quality == TIME_SERVICE_QUALITY_MANUAL ?
                                 "手动设置" : "无有效时间"));
    app_ui_pill_set(state->source_pill, quality_text,
                    quality == TIME_SERVICE_QUALITY_INVALID ?
                    APP_UI_STATUS_WARNING : APP_UI_STATUS_SUCCESS);
    if (time_service_get_local(&local_time) == ESP_OK)
    {
        (void)strftime(text, sizeof(text), "%H:%M", &local_time);
        lv_label_set_text(state->time_value, text);
        (void)strftime(text, sizeof(text), "%Y-%m-%d", &local_time);
        lv_label_set_text(state->date_value, text);
    }
    else
    {
        lv_label_set_text(state->time_value, "--:--");
        lv_label_set_text(state->date_value, "等待有效时间");
    }
}

static void _settings_info_timer(lv_timer_t *timer)
{
    _settings_info_refresh(lv_timer_get_user_data(timer));
}

static void _settings_info_mount(const app_manager_page_context_t *context)
{
    settings_info_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "时间设置", true);
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_NONE);
    lv_obj_set_scrollable(state->page.content, false);

    (void)settings_ui_add_readout(state->page.content, "当前时间",
                                  &state->time_value);
    state->date_value = lv_label_create(state->page.content);
    lv_obj_set_width(state->date_value, LV_PCT(100));
    lv_obj_set_style_text_font(state->date_value,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->date_value,
                                lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(state->date_value, "读取中");

    lv_obj_t *source_group = app_ui_group_create(state->page.content);
    (void)settings_ui_add_status_index_row(source_group, APP_IMAGE_UI_CLOCK,
                                           LV_SYMBOL_LOOP, "时间来源",
                                           &state->source_pill,
                                           APP_UI_STATUS_NEUTRAL, NULL, NULL);

    app_ui_add_body_label(state->page.content,
                          "网络校时需要设备连接 Wi-Fi");
    state->refresh_timer = app_ui_timer_create_passive(_settings_info_timer, 1000U, state);
    _settings_info_refresh(state);
}

static esp_err_t _settings_info_pause(const app_manager_page_context_t *context)
{
    settings_info_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _settings_info_resume(const app_manager_page_context_t *context)
{
    settings_info_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _settings_info_refresh(state);
}

static void _settings_info_unmount(const app_manager_page_context_t *context)
{
    settings_info_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
    state->time_value = NULL;
    state->date_value = NULL;
    state->source_pill = NULL;
}

static void _settings_about_tap_event(lv_event_t *event)
{
    settings_about_state_t *state = lv_event_get_user_data(event);
    const uint32_t now = xTaskGetTickCount();
    state->tap_count = now - state->last_tap_ms > 1500U ? 1U :
                       (uint8_t)(state->tap_count + 1U);
    state->last_tap_ms = now;
    if (state->tap_count >= 5U)
    {
        state->tap_count = 0U;
        if (app_manager_builtin_has_app(APP_MANAGER_ID_DIAGNOSTICS))
        {
            app_ui_request_run(APP_MANAGER_ID_DIAGNOSTICS);
        }
    }
}

static void _settings_about_mount(const app_manager_page_context_t *context)
{
    settings_about_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "关于与维护", true);
    lv_obj_set_style_pad_row(state->page.content, APP_UI_GAP_TIGHT, 0);

    const esp_app_desc_t *description = esp_app_get_description();

    lv_obj_t *name_button = lv_button_create(state->page.content);
    app_ui_click_only(name_button);
    lv_obj_set_width(name_button, LV_PCT(100));
    lv_obj_set_height(name_button, 52);
    lv_obj_set_style_bg_opa(name_button, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(name_button, 0, 0);
    lv_obj_set_style_shadow_width(name_button, 0, 0);
    lv_obj_set_style_pad_left(name_button, 0, 0);
    lv_obj_add_event_cb(name_button, _settings_about_tap_event,
                        LV_EVENT_CLICKED, state);
    lv_obj_t *name = lv_label_create(name_button);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BIGL), 0);
    lv_label_set_text(name, "MicroTech");
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);

    app_ui_add_section(state->page.content, "硬件");
    lv_obj_t *hardware_group = app_ui_group_create(state->page.content);
    const app_manager_device_info_t *device = app_manager_get_device_info();
    (void)app_ui_group_add_value(hardware_group, "显示",
                                 device != NULL && device->panel != NULL ?
                                 device->panel : "--", NULL);
    (void)app_ui_group_add_value(hardware_group, "平台",
                                 device != NULL && device->platform != NULL ?
                                 device->platform : "--", NULL);

    app_ui_add_section(state->page.content, "固件");
    lv_obj_t *firmware_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_value(firmware_group, "项目",
                                 description != NULL ? description->project_name :
                                 "--", NULL);
    (void)app_ui_group_add_value(firmware_group, "版本",
                                 description != NULL ? description->version : "--",
                                 NULL);
    (void)app_ui_group_add_value(firmware_group, "ESP-IDF",
                                 description != NULL ? description->idf_ver : "--",
                                 NULL);
    if (description != NULL)
    {
        char build[40];
        (void)snprintf(build, sizeof(build), "%s %s",
                       description->date, description->time);
        (void)app_ui_group_add_value(firmware_group, "构建", build, NULL);
    }

    app_ui_add_section(state->page.content, "维护");
    lv_obj_t *maintenance_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_danger(maintenance_group, LV_SYMBOL_TRASH,
                                  "恢复出厂设置", "清除本机数据并重启",
                                  _settings_open_page_event,
                                  (void *)SETTINGS_PAGE_FACTORY_RESET);
}

static void _settings_about_unmount(const app_manager_page_context_t *context)
{
    app_ui_page_destroy(&((settings_about_state_t *)context->state)->page);
}

static const app_manager_page_ops_t s_settings_root_ops =
{
    .mount = _settings_root_mount,
    .resume = _settings_root_resume,
    .unmount = _settings_root_unmount,
};

static const app_manager_page_ops_t s_settings_about_ops =
{
    .mount = _settings_about_mount,
    .unmount = _settings_about_unmount,
};

static const app_manager_page_ops_t s_settings_info_ops =
{
    .mount = _settings_info_mount,
    .resume = _settings_info_resume,
    .pause = _settings_info_pause,
    .unmount = _settings_info_unmount,
};

const app_manager_page_definition_t settings_root_page_definition =
{
    .ops = &s_settings_root_ops,
    .memory_size = sizeof(settings_root_state_t),
};

const app_manager_page_definition_t settings_about_page_definition =
{
    .ops = &s_settings_about_ops,
    .memory_size = sizeof(settings_about_state_t),
};

const app_manager_page_definition_t settings_time_page_definition =
{
    .ops = &s_settings_info_ops,
    .memory_size = sizeof(settings_info_state_t),
};

static const app_manager_page_route_t s_settings_routes[] =
{
    {
        .page_id = "root",
        .definition = &settings_root_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_DISPLAY,
        .definition = &settings_display_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_WIFI,
        .definition = &settings_wifi_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_WIFI_CREDENTIALS,
        .definition = &settings_wifi_credentials_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_BLUETOOTH,
        .definition = &settings_bluetooth_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_DEVICE,
        .definition = &settings_device_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_ABOUT,
        .definition = &settings_about_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_FACTORY_RESET,
        .definition = &settings_factory_reset_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_TIME,
        .definition = &settings_time_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_STORAGE,
        .definition = &settings_storage_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_SOUND,
        .definition = &settings_sound_page_definition,
        .user_data = NULL,
    },
};

APP_MANAGER_APP_EXPORT_META(settings, APP_IMAGE_SETTINGS_ICON, "系统设置",
                            APP_MANAGER_ID_SETTINGS, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_settings_routes, 50U,
                            "设备与电源");
