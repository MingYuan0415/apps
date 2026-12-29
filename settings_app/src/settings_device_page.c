#define DBG_TAG "settings_device"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "file_service.h"
#include "network_service.h"

typedef struct settings_device_state
{
    app_ui_page_t page;
    lv_obj_t *battery_value;
    lv_obj_t *battery_meter;
    lv_obj_t *cell;
    lv_obj_t *voltage;
    lv_obj_t *current;
    lv_obj_t *power;
    lv_obj_t *source_value;
    lv_obj_t *internet_value;
    lv_obj_t *time_value;
    lv_obj_t *storage_value;
    lv_timer_t *refresh_timer;
} settings_device_state_t;

_Static_assert(sizeof(settings_device_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Device page state exceeds the lifecycle arena slot");

static void _device_refresh(settings_device_state_t *state)
{
    power_service_snapshot_t power;
    const bool valid = power_service_get_snapshot(&power) == ESP_OK && power.valid;
    if (valid && power.info.battery_percent >= 0)
    {
        char percent[12];
        (void)snprintf(percent, sizeof(percent), "%d%%",
                       power.info.battery_percent);
        app_ui_set_status_text(state->battery_value, percent,
                               power.info.is_charging ? APP_UI_STATUS_ACCENT :
                               APP_UI_STATUS_NEUTRAL);
        settings_ui_meter_set(state->battery_meter,
                              power.info.battery_percent);
        const char *supply = power.info.is_charging ? "充电中" :
                             power.info.is_vbus_connected ? "USB 供电" :
                             power.info.is_discharging ? "电池供电" : "未充电";
        app_ui_set_status_text(state->source_value, supply, APP_UI_STATUS_NEUTRAL);
    }
    else
    {
        app_ui_set_status_text(state->battery_value, "未知",
                               APP_UI_STATUS_WARNING);
        settings_ui_meter_set(state->battery_meter, 0);
        app_ui_set_status_text(state->source_value, "未知",
                               APP_UI_STATUS_WARNING);
    }
    const bool measured = valid && power.info.battery_current_valid;
    lv_obj_set_hidden(state->cell, !measured);
    if (measured)
    {
        char value[24];
        snprintf(value, sizeof(value), "%u mV", (unsigned)power.info.battery_voltage_mv);
        app_ui_label_set_text_if(state->voltage, value);
        const int ma = power.info.battery_current_ma;
        snprintf(value, sizeof(value), "%s%d mA", ma > 0 ? "+" : "", ma);
        app_ui_label_set_text_if(state->current, value);
        snprintf(value, sizeof(value), "%u mW", (unsigned)power.battery_power_mw);
        app_ui_label_set_text_if(state->power, value);
    }
    const network_status_t network = network_service_get_status();
    const char *source = network.route == NETWORK_ROUTE_WIFI ? "Wi-Fi" :
                         network.route == NETWORK_ROUTE_PHONE ? "手机共享" : "离线";
    app_ui_set_status_text(state->internet_value, source,
                           network.route == NETWORK_ROUTE_OFFLINE ?
                           APP_UI_STATUS_NEUTRAL : APP_UI_STATUS_SUCCESS);
    struct tm local_time;
    char time[12] = "--:--";
    if (time_service_get_local(&local_time) == ESP_OK)
    {
        (void)strftime(time, sizeof(time), "%H:%M", &local_time);
    }
    app_ui_label_set_text_if(state->time_value, time);
    /* The file service owns browsing and maintenance, so its snapshot is the
     * authoritative answer; the raw SD service would report a mounted card
     * even while a destructive operation has it reserved. */
    file_service_snapshot_t files;
    const bool available = file_service_get_snapshot(&files) == ESP_OK;
    const bool mounted = available &&
                         (files.volume == FILE_SERVICE_VOLUME_READY ||
                          files.volume == FILE_SERVICE_VOLUME_BUSY);
    const bool busy = mounted && files.volume == FILE_SERVICE_VOLUME_BUSY;
    const char *storage = !available ? "未知" : !mounted ? "未挂载" :
                          busy ? "已挂载·忙" : "已挂载";
    app_ui_set_status_text(state->storage_value, storage,
                           mounted && !busy ? APP_UI_STATUS_SUCCESS : APP_UI_STATUS_WARNING);
}

static void _device_timer(lv_timer_t *timer)
{
    _device_refresh(lv_timer_get_user_data(timer));
}

static void _device_screen_off_event(lv_event_t *event)
{
    (void)event;
    const esp_err_t result = app_manager_pm_request_screen_off();
    if (result != ESP_OK)
    {
        LOG_W("screen-off request failed: %s", esp_err_to_name(result));
    }
}

static void _device_mount(const app_manager_page_context_t *context)
{
    settings_device_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "设备状态", true);
    lv_obj_set_style_pad_bottom(state->page.content, APP_UI_GAP, 0);

    lv_obj_t *battery_box = settings_ui_add_readout(state->page.content,
        "电量",
        &state->battery_value);
    lv_obj_set_style_text_font(state->battery_value, app_ui_font(APP_THEME_FONT_BIGL), 0);
    state->battery_meter = settings_ui_add_meter(battery_box,
        APP_UI_COLOR_RAIN);

    lv_obj_t *status_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_value(status_group, "供电来源", "读取中",
                                 &state->source_value);
    (void)app_ui_group_add_value(status_group, "联网方式", "读取中",
                                 &state->internet_value);

    state->cell = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_value(state->cell, "电芯电压", "--", &state->voltage);
    (void)app_ui_group_add_value(state->cell, "电芯电流", "--", &state->current);
    (void)app_ui_group_add_value(state->cell, "电芯功率", "--", &state->power);

    lv_obj_t *link_group = app_ui_group_create(state->page.content);
    state->time_value = settings_ui_add_link(link_group, APP_IMAGE_UI_CLOCK, LV_SYMBOL_LOOP,
        "时间设置", SETTINGS_PAGE_TIME);
    state->storage_value = settings_ui_add_link(link_group, APP_IMAGE_UI_FOLDER, LV_SYMBOL_SD_CARD,
        "存储管理", SETTINGS_PAGE_STORAGE);

    lv_obj_t *actions = app_ui_button_row_create(state->page.content, APP_UI_ROW_HEIGHT);
    (void)app_ui_button_create(actions, "立即熄屏", _device_screen_off_event, NULL);

    state->refresh_timer = app_ui_timer_create_passive(_device_timer, 1000U, state);
    _device_refresh(state);
}

static esp_err_t _device_pause(const app_manager_page_context_t *context)
{
    settings_device_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _device_resume(const app_manager_page_context_t *context)
{
    settings_device_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _device_refresh(state);
}

static void _device_unmount(const app_manager_page_context_t *context)
{
    settings_device_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
    state->battery_value = NULL;
    state->battery_meter = NULL;
    state->source_value = NULL;
    state->internet_value = NULL;
    state->time_value = NULL;
    state->storage_value = NULL;
}

static const app_manager_page_ops_t s_settings_device_ops =
{
    .mount = _device_mount,
    .resume = _device_resume,
    .pause = _device_pause,
    .unmount = _device_unmount,
};

const app_manager_page_definition_t settings_device_page_definition =
{
    .ops = &s_settings_device_ops,
    .memory_size = sizeof(settings_device_state_t),
};
