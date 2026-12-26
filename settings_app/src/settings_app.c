#define DBG_TAG "settings_app"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "app_wifi_credentials.h"
#include "app_wifi_settle.h"
#include "audio_service.h"
#include "settings_factory_reset_page.h"
#include "settings_keys_page.h"

#include "esp_app_desc.h"
#include "event_bus.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdlib.h>

static void _settings_level_open(lv_event_t *event)
{
    const app_manager_level_t level = (app_manager_level_t)(uintptr_t)lv_event_get_user_data(event);
    if (app_manager_level_editor_open_async(level) != ESP_OK)
    {
        (void)app_ui_toast_show(lv_obj_get_parent(lv_obj_get_parent(lv_event_get_target(event))), "系统繁忙，请重试");
    }
}

lv_obj_t *settings_ui_add_level_entry(lv_obj_t *parent, app_manager_level_t level,
                                      lv_obj_t **value_out)
{
    const bool sound = level == APP_MANAGER_LEVEL_VOLUME;
    lv_obj_t *box = lv_button_create(parent);
    lv_obj_remove_style_all(box);
    app_ui_click_only(box);
    lv_obj_set_size(box, LV_PCT(100), 144);
    lv_obj_set_style_bg_color(box, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, APP_UI_RADIUS_SHEET, 0);
    lv_obj_set_style_pad_all(box, APP_UI_CARD_PAD, 0);
    lv_obj_set_scrollable(box, false);
    lv_obj_add_event_cb(box, _settings_level_open, LV_EVENT_CLICKED, (void *)(uintptr_t)level);
    lv_obj_t *icon = app_ui_image(box, sound ? APP_IMAGE_UI_VOLUME : APP_IMAGE_UI_BRIGHTNESS,
                                  sound ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_IMAGE, 26);
    app_ui_icon_set_color(icon, sound ? APP_UI_COLOR_RAIN : APP_UI_COLOR_SUN);
    lv_obj_align(icon, LV_ALIGN_TOP_LEFT, 0, 2);
    lv_obj_t *name = lv_label_create(box);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(name, sound ? "音量" : "亮度");
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 36, 0);
    *value_out = lv_label_create(box);
    lv_obj_set_style_text_color(*value_out, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(*value_out, app_ui_font(APP_THEME_FONT_TITLE), 0);
    lv_label_set_text(*value_out, "--");
    lv_obj_align(*value_out, LV_ALIGN_BOTTOM_LEFT, 0, 4);
    lv_obj_t *arrow = app_ui_image(box, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 28);
    app_ui_icon_set_color(arrow, APP_UI_COLOR_FAINT);
    lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, 0, 0);
    return box;
}

typedef struct settings_root_state
{
    app_ui_page_t page;
    lv_obj_t *display;
    lv_obj_t *sound;
    lv_obj_t *wifi;
    lv_obj_t *bluetooth;
    lv_obj_t *device;
    lv_timer_t *refresh_timer;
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
    lv_obj_t *source_value;
    lv_timer_t *refresh_timer;
} settings_info_state_t;

_Static_assert(sizeof(settings_root_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Settings root state exceeds the lifecycle arena slot");
_Static_assert(sizeof(settings_about_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Settings about state exceeds the lifecycle arena slot");
_Static_assert(sizeof(settings_info_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Settings info state exceeds the lifecycle arena slot");

static void _settings_open_setup_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        app_ui_request_open_page(APP_MANAGER_ID_SETUP, "root");
    }
}

static void _settings_level_create(lv_obj_t *parent, lv_obj_t **value,
                                   const char *title, const char *page_id,
                                   uint32_t icon, const char *symbol, uint32_t color)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    app_ui_click_only(button);
    lv_obj_set_size(button, 0, LV_PCT(100));
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_hor(button, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_ver(button, APP_UI_GAP, 0);
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(button, settings_ui_open_page_event, LV_EVENT_CLICKED, (void *)page_id);

    lv_obj_t *top = app_ui_button_row_create(button, 28);
    lv_obj_set_style_pad_column(top, 0, 0);
    lv_obj_t *caption = lv_label_create(top);
    lv_obj_set_style_text_font(caption, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(caption, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(caption, title);
    app_ui_icon_set_color(app_ui_image(top, APP_IMAGE_UI_CHEVRON_RIGHT,
                                       LV_SYMBOL_RIGHT, 24), APP_UI_COLOR_FAINT);

    lv_obj_t *row = app_ui_button_row_create(button, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_icon_set_color(app_ui_image(row, icon, symbol, 24), color);
    *value = lv_label_create(row);
    lv_obj_set_style_text_font(*value, app_ui_font(APP_THEME_FONT_HEAD), 0);
    lv_obj_set_style_text_color(*value, lv_color_hex(APP_UI_COLOR_TEXT), 0);
}

static void _settings_root_status(lv_obj_t *label, const char *text, app_ui_status_t status)
{
    if (strcmp(lv_label_get_text(label), text) != 0)
    {
        app_ui_set_status_text(label, text, status);
    }
}

static void _settings_root_render(settings_root_state_t *state)
{
    char text[32];
    const unsigned brightness = app_manager_screen_brightness_percent(app_manager_screen_get_brightness());
    (void)snprintf(text, sizeof(text), "%u%%", brightness);
    app_ui_label_set_text_if(state->display, text);

    uint8_t volume = 0U;
    bool muted = false;
    if (audio_service_get_volume(&volume) != ESP_OK || volume > 100U)
    {
        app_ui_label_set_text_if(state->sound, "--");
    }
    else if (audio_service_get_mute(&muted) == ESP_OK && muted)
    {
        app_ui_label_set_text_if(state->sound, "静音");
    }
    else
    {
        (void)snprintf(text, sizeof(text), "%u%%", (unsigned)volume);
        app_ui_label_set_text_if(state->sound, text);
    }

    app_ui_status_t wifi_status = APP_UI_STATUS_NEUTRAL;
    connectivity_manager_status_snapshot_t wifi_snapshot = {0};
    if (connectivity_manager_get_status(&wifi_snapshot) != ESP_OK || !wifi_snapshot.available)
    {
        wifi_status = APP_UI_STATUS_ERROR;
    }
    else if (wifi_snapshot.state == CONNECTIVITY_MANAGER_STATE_IP_READY &&
             wifi_snapshot.ipv4_address != 0U)
    {
        wifi_status = wifi_snapshot.profile_persisted ? APP_UI_STATUS_SUCCESS : APP_UI_STATUS_WARNING;
    }
    else if (wifi_snapshot.state == CONNECTIVITY_MANAGER_STATE_CONNECTING ||
             wifi_snapshot.state == CONNECTIVITY_MANAGER_STATE_WAITING_IP)
    {
        wifi_status = APP_UI_STATUS_ACCENT;
    }
    else if (wifi_snapshot.failure != CONNECTIVITY_MANAGER_FAILURE_NONE)
    {
        wifi_status = APP_UI_STATUS_WARNING;
    }
    _settings_root_status(state->wifi, app_wifi_summary(&wifi_snapshot), wifi_status);

    const char *bt = "不可用";
    app_ui_status_t bt_status = APP_UI_STATUS_ERROR;
    device_link_service_status_t bluetooth;
    if (device_link_service_get_status(&bluetooth) == ESP_OK && bluetooth.available)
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
        else if (bluetooth.revoke_pending)
        {
            bt = "解绑中";
            bt_status = APP_UI_STATUS_ACCENT;
        }
        else if (!bluetooth.enabled)
        {
            bt = "已关闭";
        }
        else if (bluetooth.bound)
        {
            bt = bluetooth.client_connected ? "已连接" : "已绑定";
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
    _settings_root_status(state->bluetooth, bt, bt_status);

    power_service_snapshot_t power;
    if (power_service_get_snapshot(&power) == ESP_OK && power.valid &&
            power.info.battery_percent >= 0)
    {
        (void)snprintf(text, sizeof(text), "%s %d%%", power.info.is_charging ? "充电" : "电量",
                       (int)power.info.battery_percent);
        app_ui_label_set_text_if(state->device, text);
    }
    else
    {
        app_ui_label_set_text_if(state->device, "电量未知");
    }
}

static void _settings_root_timer(lv_timer_t *timer)
{
    _settings_root_render(lv_timer_get_user_data(timer));
}

static void _settings_root_mount(const app_manager_page_context_t *context)
{
    settings_root_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    settings_keys_reset_selection();
    app_ui_page_create(&state->page, "系统设置", true);
    lv_obj_t *root = state->page.content;
    lv_obj_set_scroll_dir(root, LV_DIR_NONE);
    lv_obj_set_scrollable(root, false);
    lv_obj_set_style_pad_top(root, 0, 0);
    lv_obj_set_style_pad_bottom(root, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_row(root, APP_UI_GAP_TIGHT, 0);

    lv_obj_t *levels = app_ui_button_row_create(root, 0);
    lv_obj_set_flex_grow(levels, 1);
    lv_obj_set_style_pad_column(levels, APP_UI_GAP_TIGHT, 0);
    _settings_level_create(levels, &state->display, "显示与电源", SETTINGS_PAGE_DISPLAY,
                           APP_IMAGE_UI_BRIGHTNESS, LV_SYMBOL_EYE_OPEN, APP_UI_COLOR_SUN);
    _settings_level_create(levels, &state->sound, "声音", SETTINGS_PAGE_SOUND,
                           APP_IMAGE_UI_VOLUME, LV_SYMBOL_VOLUME_MAX, APP_UI_COLOR_RAIN);

    lv_obj_t *group = app_ui_group_create(root);
    state->wifi = settings_ui_add_link(group, APP_IMAGE_UI_WIFI, LV_SYMBOL_WIFI,
                                       "Wi-Fi", SETTINGS_PAGE_WIFI);
    state->bluetooth = settings_ui_add_link(group, APP_IMAGE_UI_BLUETOOTH, LV_SYMBOL_BLUETOOTH,
                                            "蓝牙", SETTINGS_PAGE_BLUETOOTH);
    (void)settings_ui_add_link(group, 0, LV_SYMBOL_KEYBOARD,
                               "按键设置", SETTINGS_PAGE_KEYS);
    state->device = settings_ui_add_link(group, APP_IMAGE_UI_POWER, LV_SYMBOL_POWER,
                                         "设备状态", SETTINGS_PAGE_DEVICE);

    lv_obj_t *footer = app_ui_button_row_create(root, APP_UI_CHIP_HEIGHT);
    lv_obj_set_style_pad_column(footer, APP_UI_GAP_TIGHT, 0);
    if (app_manager_builtin_has_app(APP_MANAGER_ID_SETUP))
    {
        (void)app_ui_button_create(footer, "连接向导", _settings_open_setup_event, NULL);
    }
    (void)app_ui_button_create(footer, "关于与维护", settings_ui_open_page_event,
                               (void *)SETTINGS_PAGE_ABOUT);
    state->refresh_timer = app_ui_timer_create_passive(_settings_root_timer, 1000U, state);
    _settings_root_render(state);
}

static void _settings_root_resume(const app_manager_page_context_t *context)
{
    settings_root_state_t *state = context->state;
    _settings_root_render(state);
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
}

static esp_err_t _settings_root_pause(const app_manager_page_context_t *context)
{
    settings_root_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _settings_root_unmount(const app_manager_page_context_t *context)
{
    settings_root_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static void _settings_info_refresh(settings_info_state_t *state)
{
    const time_service_quality_t quality = time_service_get_quality();
    struct tm local_time;
    char text[64];
    const char *quality_text = "未校准";
    switch (quality)
    {
    case TIME_SERVICE_QUALITY_NTP:
        quality_text = "网络校时";
        break;
    case TIME_SERVICE_QUALITY_PHONE:
        quality_text = "手机校时";
        break;
    case TIME_SERVICE_QUALITY_RTC:
        quality_text = "RTC";
        break;
    case TIME_SERVICE_QUALITY_MANUAL:
        quality_text = "手动设置";
        break;
    default:
        break;
    }
    app_ui_set_status_text(state->source_value, quality_text,
                           quality == TIME_SERVICE_QUALITY_INVALID ?
                           APP_UI_STATUS_WARNING : APP_UI_STATUS_SUCCESS);
    if (time_service_get_local(&local_time) == ESP_OK)
    {
        (void)strftime(text, sizeof(text), "%H:%M", &local_time);
        app_ui_label_set_text_if(state->time_value, text);
        (void)strftime(text, sizeof(text), "%Y-%m-%d", &local_time);
        app_ui_label_set_text_if(state->date_value, text);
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

    lv_obj_set_flex_align(state->page.content, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *clock = settings_ui_add_readout(state->page.content, "当前时间",
        &state->time_value);
    lv_obj_set_flex_align(clock, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_text_align(state->time_value, LV_TEXT_ALIGN_CENTER, 0);
    state->date_value = lv_label_create(clock);
    lv_obj_set_width(state->date_value, LV_PCT(100));
    lv_obj_set_style_text_align(state->date_value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(state->date_value,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->date_value,
                                lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(state->date_value, "读取中");

    lv_obj_t *source_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_value(source_group, "时间来源", "", &state->source_value);
    (void)app_ui_group_add_nav_image(source_group, APP_IMAGE_UI_WIFI, LV_SYMBOL_WIFI,
                                     "Wi-Fi", "联网后自动校时", settings_ui_open_page_event,
                                     (void *)SETTINGS_PAGE_WIFI);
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
    state->source_value = NULL;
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
    lv_obj_set_style_bg_opa(name_button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(name_button, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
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
    (void)settings_ui_add_detail(hardware_group, "显示",
                                 device != NULL && device->panel != NULL ? device->panel : "--");
    (void)settings_ui_add_detail(hardware_group, "平台",
                                 device != NULL && device->platform != NULL ? device->platform : "--");

    app_ui_add_section(state->page.content, "固件");
    lv_obj_t *firmware_group = app_ui_group_create(state->page.content);
    (void)settings_ui_add_detail(firmware_group, "项目",
                                 description != NULL ? description->project_name : "--");
    (void)settings_ui_add_detail(firmware_group, "版本",
                                 description != NULL ? description->version : "--");
    (void)settings_ui_add_detail(firmware_group, "ESP-IDF",
                                 description != NULL ? description->idf_ver : "--");
    if (description != NULL)
    {
        char build[40];
        (void)snprintf(build, sizeof(build), "%s\n%s",
                       description->date, description->time);
        (void)settings_ui_add_detail(firmware_group, "构建", build);
    }

    app_ui_add_section(state->page.content, "维护");
    lv_obj_t *maintenance_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_danger(maintenance_group, LV_SYMBOL_TRASH,
                                  "恢复出厂设置", "清除数据并重启",
                                  settings_ui_open_page_event,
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
    .pause = _settings_root_pause,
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
        .page_id = APP_WIFI_CREDENTIALS_PAGE_ID,
        .definition = &app_wifi_credentials_page_definition,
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
    {
        .page_id = SETTINGS_PAGE_KEYS,
        .definition = &settings_keys_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = SETTINGS_PAGE_KEYS_PICKER,
        .definition = &settings_keys_picker_page_definition,
        .user_data = NULL,
    },
};

APP_MANAGER_APP_EXPORT_META(settings, APP_IMAGE_SETTINGS_ICON, "系统设置",
                            APP_MANAGER_ID_SETTINGS, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_settings_routes, 50U,
                            "设备与电源");
