#include "setup_flow.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "app_wifi_credentials.h"
#include "event_bus.h"

#include <stdio.h>
#include <string.h>

#define SETUP_SCAN_TIMEOUT_MS 40000U

typedef struct setup_wifi
{
    app_ui_page_t page;
    lv_obj_t *notice;
    lv_obj_t *list;
    lv_obj_t *retry;
    lv_timer_t *timer;
    event_bus_sub_handle_t subscription;
    connectivity_manager_operation_id_t operation;
    connectivity_manager_scan_snapshot_t scan;
    const char *scan_error;
    uint32_t started;
} setup_wifi_t;

_Static_assert(sizeof(setup_wifi_t) <= APP_MANAGER_PAGE_STATE_BYTES, "Setup Wi-Fi exceeds slot");

static void _wifi_choose(lv_event_t *event)
{
    setup_wifi_t *state = lv_event_get_user_data(event);
    const connectivity_manager_scan_record_t *record = lv_obj_get_user_data(lv_event_get_current_target(event));
    const esp_err_t result = app_wifi_credentials_open(APP_MANAGER_ID_SETUP,
        record != NULL ? record->ssid : NULL,
        record != NULL ? record->security : CONNECTIVITY_MANAGER_SECURITY_PERSONAL);
    if (result != ESP_OK)
    {
        app_ui_set_status_text(state->notice, result == ESP_ERR_NOT_SUPPORTED ?
                               "不支持该网络的加密方式" : "无法打开输入页面，请重试", APP_UI_STATUS_ERROR);
    }
}

static void _wifi_render(setup_wifi_t *state)
{
    lv_obj_clean(state->list);
    lv_obj_remove_state(state->retry, LV_STATE_DISABLED);
    const bool empty = state->scan.record_count == 0U;
    const char *notice = empty ? "未发现网络，可重新扫描" :
                         state->scan.truncated ? "仅显示部分网络" : "选择附近的 Wi-Fi";
    if (state->scan_error != NULL)
    {
        notice = empty ? state->scan_error : "扫描失败，显示上次结果";
    }
    app_ui_set_status_text(state->notice, notice, state->scan_error == NULL ?
                           APP_UI_STATUS_NEUTRAL : APP_UI_STATUS_WARNING);
    lv_obj_set_hidden(state->list, empty);
    for (size_t index = 0; index < state->scan.record_count; ++index)
    {
        connectivity_manager_scan_record_t *record = &state->scan.records[index];
        const char *security = record->security == CONNECTIVITY_MANAGER_SECURITY_OPEN ? "开放" :
                               record->security == CONNECTIVITY_MANAGER_SECURITY_PERSONAL ? "加密" : "不支持";
        char detail[48];
        snprintf(detail, sizeof(detail), "%s · %s", security, record->rssi >= -60 ? "信号强" :
                 record->rssi >= -75 ? "信号良好" : "信号较弱");
        lv_obj_t *row = app_ui_group_add_network(state->list, record->ssid, detail,
            APP_UI_STATUS_NEUTRAL, _wifi_choose, state);
        if (row != NULL)
        {
            lv_obj_set_user_data(row, record);
        }
    }
}

static esp_err_t _wifi_cancel(setup_wifi_t *state)
{
    if (state->operation != 0U)
    {
        const esp_err_t result = connectivity_manager_cancel(state->operation);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND && result != ESP_ERR_INVALID_STATE)
        {
            return result;
        }
        state->operation = 0U;
    }
    return ESP_OK;
}

static void _wifi_result(setup_wifi_t *state, const connectivity_manager_scan_snapshot_t *scan)
{
    if (state->operation == 0U || scan->operation_id != state->operation || scan->running)
    {
        return;
    }
    state->operation = 0U;
    lv_timer_pause(state->timer);
    if (scan->last_error == ESP_OK && !scan->operation_canceled &&
            scan->record_count <= CONNECTIVITY_MANAGER_MAX_SCAN_RECORDS)
    {
        state->scan = *scan;
        state->scan_error = NULL;
    }
    else
    {
        state->scan_error = "扫描失败，请重试";
    }
    _wifi_render(state);
}

static void _wifi_event(event_bus_msg_id_t id, uint32_t subtype, const void *payload,
                        size_t size, void *user_data)
{
    if (id == CONNECTIVITY_MANAGER_MSG && subtype == CONNECTIVITY_MANAGER_MSG_SUB_TYPE_SCAN_SNAPSHOT &&
            payload != NULL && size == sizeof(connectivity_manager_scan_snapshot_t))
    {
        connectivity_manager_scan_snapshot_t scan;
        memcpy(&scan, payload, sizeof(scan));
        _wifi_result(user_data, &scan);
    }
}

static void _wifi_poll(lv_timer_t *timer)
{
    setup_wifi_t *state = lv_timer_get_user_data(timer);
    connectivity_manager_scan_snapshot_t scan;
    if (connectivity_manager_get_scan_snapshot(&scan) == ESP_OK)
    {
        _wifi_result(state, &scan);
    }
    if (state->operation != 0U && lv_tick_get() - state->started >= SETUP_SCAN_TIMEOUT_MS &&
            _wifi_cancel(state) == ESP_OK)
    {
        lv_timer_pause(timer);
        state->scan_error = "扫描超时，请重试";
        _wifi_render(state);
    }
}

static void _wifi_scan(setup_wifi_t *state)
{
    if (state->operation != 0U)
    {
        return;
    }
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID && state->timer != NULL)
    {
        (void)event_bus_subscribe(CONNECTIVITY_MANAGER_MSG, CONNECTIVITY_MANAGER_MSG_SUB_TYPE_SCAN_SNAPSHOT,
                                  _wifi_event, state, EVENT_BUS_DISPATCH_UI, &state->subscription);
    }
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID ||
            connectivity_manager_request_scan(&state->operation) != ESP_OK)
    {
        state->scan_error = "无法开始扫描，请重试";
        _wifi_render(state);
        return;
    }
    state->started = lv_tick_get();
    lv_obj_set_hidden(state->list, true);
    lv_obj_add_state(state->retry, LV_STATE_DISABLED);
    app_ui_set_status_text(state->notice, "正在扫描附近网络…", APP_UI_STATUS_ACCENT);
    lv_timer_resume(state->timer);
}

static void _wifi_rescan(lv_event_t *event)
{
    _wifi_scan(lv_event_get_user_data(event));
}

static void _wifi_mount(const app_manager_page_context_t *context)
{
    setup_wifi_t *state = context->state;
    app_ui_page_create(&state->page, "连接 Wi-Fi", true);
    lv_obj_t *content = state->page.content;
    state->notice = app_ui_add_body_label(content, "");
    lv_obj_t *row = app_ui_button_row_create(content, APP_UI_CHIP_HEIGHT);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, APP_UI_BUTTON_HEIGHT, 0);
    state->retry = app_ui_icon_button_create(row, APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH,
        APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _wifi_rescan, state);
    lv_obj_set_style_opa(state->retry, LV_OPA_40, LV_STATE_DISABLED);
    (void)app_ui_icon_button_create(row, APP_IMAGE_UI_PLUS, LV_SYMBOL_PLUS,
                                    APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _wifi_choose, state);
    state->list = app_ui_group_create(content);
    state->timer = app_ui_timer_create_passive(_wifi_poll, 250U, state);
}

static void _wifi_resume(const app_manager_page_context_t *context)
{
    setup_wifi_t *state = context->state;
    if (state->scan.record_count != 0U || state->scan_error != NULL)
    {
        _wifi_render(state);
    }
    else
    {
        _wifi_scan(state);
    }
}

static esp_err_t _wifi_pause(const app_manager_page_context_t *context)
{
    setup_wifi_t *state = context->state;
    if (state->operation != 0U)
    {
        const esp_err_t result = _wifi_cancel(state);
        if (result != ESP_OK)
        {
            return result;
        }
        state->scan = (connectivity_manager_scan_snapshot_t)
        {
            0
        };
        state->scan_error = NULL;
    }
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        const esp_err_t result = event_bus_unsubscribe(state->subscription);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND)
        {
            _wifi_render(state);
            return result;
        }
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    return ESP_OK;
}

static void _wifi_unmount(const app_manager_page_context_t *context)
{
    setup_wifi_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    app_ui_page_destroy(&state->page);
}

static const app_manager_page_ops_t s_wifi_ops =
{
    .mount = _wifi_mount, .resume = _wifi_resume, .pause = _wifi_pause, .unmount = _wifi_unmount,
};

const app_manager_page_definition_t setup_wifi_definition =
{
    .ops = &s_wifi_ops, .memory_size = sizeof(setup_wifi_t),
};
