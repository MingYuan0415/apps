#include "setup_flow.h"
#include "setup_wifi_adapter.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "app_wifi_settle.h"
#include "apps_device_link_window.h"

#include <stdio.h>
#include <string.h>

typedef struct setup_phone
{
    app_ui_page_t page;
    lv_obj_t *code;
    lv_obj_t *hint;
    lv_obj_t *remaining;
    lv_obj_t *confirm;
    lv_obj_t *accept;
    lv_obj_t *retry;
    lv_obj_t *local;
    lv_timer_t *timer;
    apps_pair_window_t window;
    setup_wifi_adapter_t adapter;
    event_bus_sub_handle_t subscription;
    device_link_confirmation_token_t token;
    device_link_confirmation_token_t submitted;
    device_link_confirmation_token_t failed_token;
    uint64_t generation;
    connectivity_manager_operation_id_t initial_connection;
    char retry_ssid[CONNECTIVITY_MANAGER_SSID_MAX_BYTES + 1U];
    bool begin;
    bool holding;
    bool returning;
} setup_phone_t;

_Static_assert(sizeof(setup_phone_t) <= APP_MANAGER_PAGE_STATE_BYTES, "Setup phone exceeds slot");

static void _phone_hold(setup_phone_t *state, uint32_t remaining)
{
    if (state->holding != (remaining != 0U))
    {
        state->holding = remaining != 0U;
        app_manager_pm_hold_display(remaining);
    }
}

static void _phone_show(setup_phone_t *state, const char *code, const char *hint,
                        const char *footer, const char *retry)
{
    app_ui_label_set_text_if(state->code, code);
    app_ui_label_set_text_if(state->hint, hint);
    app_ui_label_set_text_if(state->remaining, footer);
    lv_obj_set_hidden(state->remaining, footer[0] == '\0');
    lv_obj_set_hidden(state->confirm, state->token == 0U);
    lv_obj_set_hidden(lv_obj_get_parent(state->retry), retry == NULL);
    lv_obj_set_hidden(lv_obj_get_parent(state->local), state->token != 0U);
    if (retry != NULL)
    {
        app_ui_button_set_text(state->retry, retry);
    }
}

static void _phone_bound(setup_phone_t *state, const device_link_service_status_t *link)
{
    connectivity_manager_status_snapshot_t wifi;
    if (connectivity_manager_get_status(&wifi) != ESP_OK || !wifi.available)
    {
        _phone_show(state, "已绑定", "Wi-Fi 服务不可用，请重启设备", "", NULL);
        lv_obj_set_hidden(lv_obj_get_parent(state->local), true);
        return;
    }
    if (wifi.state == CONNECTIVITY_MANAGER_STATE_OFFLINE)
    {
        _phone_show(state, "已绑定", "Wi-Fi 启动失败，请用本机重新扫描", "", NULL);
        return;
    }
    const bool connected = setup_flow_connected(&wifi);
    if (setup_wifi_adapter_has_operation(&state->adapter))
    {
        _phone_show(state, "Wi-Fi", "连接中", state->retry_ssid, NULL);
        return;
    }
    if (connected && wifi.link_operation_id != 0U && wifi.link_operation_id != state->initial_connection)
    {
        if (setup_flow_fallback(&wifi))
        {
            memcpy(state->retry_ssid, wifi.requested_ssid, sizeof(state->retry_ssid));
            _phone_show(state, "Wi-Fi", "未连上目标网络", state->retry_ssid, "重试连接");
            return;
        }
        if (!state->returning)
        {
            state->returning = setup_flow_open(SETUP_ROOT) == ESP_OK;
        }
        _phone_show(state, "已连接", wifi.connected_ssid, "", NULL);
        return;
    }
    if (wifi.state == CONNECTIVITY_MANAGER_STATE_CONNECTING ||
            wifi.state == CONNECTIVITY_MANAGER_STATE_WAITING_IP ||
            wifi.state == CONNECTIVITY_MANAGER_STATE_SCANNING ||
            wifi.state == CONNECTIVITY_MANAGER_STATE_RETRY_WAIT)
    {
        _phone_show(state, "Wi-Fi", app_wifi_summary(&wifi), wifi.attempt_ssid, NULL);
        return;
    }
    const char *warning = app_wifi_link_warning(&wifi, true);
    if (warning != NULL || wifi.failure == CONNECTIVITY_MANAGER_FAILURE_STORAGE)
    {
        state->retry_ssid[0] = '\0';
        _phone_show(state, "已绑定", warning != NULL ? warning : app_wifi_failure(wifi.failure),
                    wifi.connected_ssid, NULL);
        return;
    }
    const char *hint = link->control_ready ? "用手机为设备连接 Wi-Fi" :
                       "用配套 App 重新连接 MT";
    if (link->recovery_pending)
    {
        hint = "等待手机重连";
    }
    else if (link->client_connected && !link->authenticated)
    {
        hint = "等待手机验证";
    }
    else if (link->authenticated && !link->control_ready)
    {
        hint = "等待 App 就绪";
    }
    if (wifi.failure != CONNECTIVITY_MANAGER_FAILURE_NONE)
    {
        hint = app_wifi_failure(wifi.failure);
    }
    else if (wifi.saved_profile && link->control_ready && !connected)
    {
        hint = "请在手机上发起连接";
    }
    if (!wifi.saved_profile || connected || wifi.failure == CONNECTIVITY_MANAGER_FAILURE_NONE)
    {
        state->retry_ssid[0] = '\0';
    }
    if (state->retry_ssid[0] == '\0' && wifi.saved_profile && !connected &&
            (!link->control_ready || wifi.failure != CONNECTIVITY_MANAGER_FAILURE_NONE))
    {
        memcpy(state->retry_ssid, wifi.ssid, sizeof(state->retry_ssid));
    }
    const bool retry = state->retry_ssid[0] != '\0';
    _phone_show(state, "已绑定", hint, retry ? state->retry_ssid : wifi.ssid,
                retry ? "连接已保存网络" : NULL);
}

static void _phone_refresh(setup_phone_t *state)
{
    device_link_service_status_t link;
    const bool available = device_link_service_get_status(&link) == ESP_OK && link.available;
    if (available && link.generation < state->generation)
    {
        return;
    }
    const bool advanced = available && link.generation > state->generation;
    if (!available || !link.pending_confirmation || link.confirmation_token != state->submitted)
    {
        state->submitted = 0U;
    }
    else if (advanced && link.last_error != ESP_OK)
    {
        state->failed_token = state->submitted;
        state->submitted = 0U;
    }
    state->token = 0U;
    if (!available || !link.bound || link.revoke_pending || !link.enabled || link.policy_error != ESP_OK ||
            link.state == DEVICE_LINK_SERVICE_STATE_ERROR)
    {
        state->retry_ssid[0] = '\0';
    }
    if (!available || link.state == DEVICE_LINK_SERVICE_STATE_ERROR)
    {
        _phone_hold(state, 0U);
        const bool stuck = available && link.active;
        _phone_show(state, "MT", stuck ? "蓝牙关闭失败，需要重启" :
                    "蓝牙不可用，请重试", "", stuck ? NULL : "重试");
        return;
    }
    state->generation = link.generation;
    if (link.revoke_pending)
    {
        _phone_hold(state, 0U);
        _phone_show(state, "MT", link.revoke_error != ESP_OK ? "解绑未完成，请重启" :
                    link.enabled ? "正在解除绑定" : "开启蓝牙完成解绑", "",
                    !link.enabled && !link.transitioning ? "开启蓝牙" : NULL);
        return;
    }
    const char *progress = apps_pair_window_observe(&state->window, &link);
    const bool pairing = state->window.phase == APPS_PAIR_OPEN && link.active && !link.bound;
    _phone_hold(state, pairing ? link.window_remaining_ms : 0U);
    if (link.bound)
    {
        if (link.transitioning || !link.enabled || link.policy_error != ESP_OK)
        {
            _phone_show(state, "已绑定", link.transitioning ? "正在开启蓝牙" : "蓝牙未开启",
                        "", link.transitioning ? NULL : "开启蓝牙");
        }
        else
        {
            _phone_bound(state, &link);
        }
        return;
    }
    if (!pairing)
    {
        const bool retry = state->window.phase == APPS_PAIR_FAILED || state->window.phase == APPS_PAIR_IDLE;
        _phone_show(state, "MT", progress != NULL ? progress : "配对窗口已关闭", "",
                    retry ? "重新配对" : NULL);
        return;
    }
    char remaining[32];
    const unsigned seconds = (link.window_remaining_ms + 999U) / 1000U;
    snprintf(remaining, sizeof(remaining), "剩余 %u:%02u", seconds / 60U, seconds % 60U);
    if (link.pending_confirmation && link.confirmation_token != 0U)
    {
        if (state->submitted == link.confirmation_token)
        {
            _phone_show(state, "MT", "正在确认绑定", remaining, NULL);
            return;
        }
        char code[8];
        snprintf(code, sizeof(code), "%06u", (unsigned)(link.numeric_comparison % 1000000U));
        state->token = link.confirmation_token;
        _phone_show(state, code, state->failed_token == state->token ? "确认提交失败，请重试" :
                    "核对手机上的数字后确认", remaining, NULL);
        return;
    }
    _phone_show(state, "MT", link.client_connected ? "手机已连接，等待配对" :
                "在配套 App 中查找 MT", remaining, NULL);
}

static void _phone_begin(setup_phone_t *state)
{
    device_link_service_status_t link;
    if (device_link_service_get_status(&link) == ESP_OK && (link.bound || link.revoke_pending))
    {
        if (!link.enabled || !link.desired_enabled || link.policy_error != ESP_OK)
        {
            (void)device_link_service_set_enabled(true, 0U);
        }
    }
    else
    {
        if (state->window.phase != APPS_PAIR_IDLE && apps_pair_window_cancel(&state->window) != ESP_OK)
        {
            app_ui_toast_show(state->page.root, "无法关闭配对窗口，请重试");
            return;
        }
        apps_pair_window_begin(&state->window);
    }
    _phone_refresh(state);
}

static void _phone_action(lv_event_t *event)
{
    setup_phone_t *state = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target(event);
    if (button == state->local)
    {
        if (setup_flow_open(SETUP_WIFI) != ESP_OK)
        {
            app_ui_toast_show(state->page.root, "无法打开配网页面，请重试");
        }
    }
    else if (button == state->retry)
    {
        if (state->retry_ssid[0] != '\0')
        {
            if (setup_wifi_adapter_reconnect_saved(&state->adapter, state->retry_ssid) != ESP_OK)
            {
                app_ui_toast_show(state->page.root, "暂时无法连接，请重试");
            }
            _phone_refresh(state);
        }
        else
        {
            _phone_begin(state);
        }
    }
    else if (state->token != 0U)
    {
        const bool accept = button == state->accept;
        const esp_err_t result = device_link_service_confirm_binding(state->token, accept);
        state->failed_token = result == ESP_OK ? 0U : state->token;
        if (result == ESP_OK)
        {
            state->submitted = state->token;
            if (!accept)
            {
                (void)apps_pair_window_cancel(&state->window);
            }
        }
        _phone_refresh(state);
    }
}

static void _phone_event(event_bus_msg_id_t id, uint32_t subtype, const void *payload,
                         size_t size, void *user_data)
{
    if (id == DEVICE_LINK_SERVICE_MSG && subtype == DEVICE_LINK_SERVICE_MSG_SUB_TYPE_STATUS &&
            payload != NULL && size == sizeof(device_link_service_status_t))
    {
        _phone_refresh(user_data);
    }
}

static void _phone_network(const connectivity_manager_status_snapshot_t *status,
                           setup_wifi_status_scope_t scope, void *user_data)
{
    (void)status;
    (void)scope;
    _phone_refresh(user_data);
}

static void _phone_tick(lv_timer_t *timer)
{
    _phone_refresh(lv_timer_get_user_data(timer));
}

static void _phone_start(const app_manager_page_context_t *context)
{
    setup_phone_t *state = context->state;
    state->begin = true;
    connectivity_manager_status_snapshot_t status;
    if (connectivity_manager_get_status(&status) == ESP_OK)
    {
        state->initial_connection = status.link_operation_id;
    }
}

static lv_obj_t *_phone_label(lv_obj_t *parent, app_theme_font_id_t font, uint32_t color)
{
    lv_obj_t *label = app_ui_add_body_label(parent, "");
    lv_obj_set_style_text_font(label, app_ui_font(font), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

static void _phone_mount(const app_manager_page_context_t *context)
{
    setup_phone_t *state = context->state;
    app_ui_page_create(&state->page, "手机配网", true);
    lv_obj_t *content = state->page.content;
    lv_obj_set_style_pad_row(content, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *group = lv_obj_create(content);
    lv_obj_remove_style_all(group);
    lv_obj_set_size(group, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(group, 192, 0);
    lv_obj_set_style_pad_ver(group, APP_UI_GAP, 0);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(group, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(group, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(group, false);
    state->code = _phone_label(group, APP_THEME_FONT_HUGE, APP_UI_COLOR_RAIN);
    state->remaining = _phone_label(group, APP_THEME_FONT_SMALL, APP_UI_COLOR_MUTED);
    state->hint = _phone_label(group, APP_THEME_FONT_BODY, APP_UI_COLOR_TEXT);
    lv_obj_set_style_text_line_space(state->hint, 4, 0);
    state->confirm = app_ui_button_row_create(content, APP_UI_ROW_HEIGHT);
    state->accept = app_ui_button_create(state->confirm, "确认绑定", _phone_action, state);
    app_ui_button_set_kind(state->accept, APP_UI_BUTTON_PRIMARY);
    app_ui_button_create(state->confirm, "拒绝", _phone_action, state);
    state->retry = app_ui_button_create(app_ui_button_row_create(content, APP_UI_CHIP_HEIGHT),
                                        "重试", _phone_action, state);
    app_ui_button_set_kind(state->retry, APP_UI_BUTTON_PRIMARY);
    lv_obj_t *row = app_ui_button_row_create(content, APP_UI_CHIP_HEIGHT);
    state->local = app_ui_button_create(row, "改用本机配网", _phone_action, state);
    state->timer = app_ui_timer_create_passive(_phone_tick, 500U, state);
}

static void _phone_resume(const app_manager_page_context_t *context)
{
    setup_phone_t *state = context->state;
    state->returning = false;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        (void)event_bus_subscribe(DEVICE_LINK_SERVICE_MSG, DEVICE_LINK_SERVICE_MSG_SUB_TYPE_STATUS,
                                  _phone_event, state, EVENT_BUS_DISPATCH_UI, &state->subscription);
    }
    if (state->begin)
    {
        state->begin = false;
        _phone_begin(state);
    }
    if (setup_wifi_adapter_open(&state->adapter, _phone_network, state) != ESP_OK)
    {
        _phone_refresh(state);
    }
    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
    }
}

static esp_err_t _phone_pause(const app_manager_page_context_t *context)
{
    setup_phone_t *state = context->state;
    esp_err_t result = apps_pair_window_cancel(&state->window);
    if (result != ESP_OK)
    {
        return result;
    }
    result = setup_wifi_adapter_close(&state->adapter);
    if (result != ESP_OK)
    {
        return result;
    }
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        result = event_bus_unsubscribe(state->subscription);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND)
        {
            (void)setup_wifi_adapter_open(&state->adapter, _phone_network, state);
            return result;
        }
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    _phone_hold(state, 0U);
    state->token = 0U;
    app_ui_label_set_text_if(state->code, "");
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    return ESP_OK;
}

static void _phone_unmount(const app_manager_page_context_t *context)
{
    setup_phone_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    app_ui_page_destroy(&state->page);
}

static const app_manager_page_ops_t s_phone_ops =
{
    .start = _phone_start, .mount = _phone_mount, .resume = _phone_resume,
    .pause = _phone_pause, .unmount = _phone_unmount,
};

const app_manager_page_definition_t setup_phone_definition =
{
    .ops = &s_phone_ops, .memory_size = sizeof(setup_phone_t),
};
