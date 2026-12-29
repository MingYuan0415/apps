#define DBG_TAG "settings_wifi"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "app_wifi_credentials.h"
#include "app_wifi_settle.h"

#define WIFI_POWER_WAIT_MS 15000U
#define WIFI_SCAN_WAIT_MS 40000U
#define WIFI_NOTICE_MS 4000U

typedef enum
{
    WIFI_ACTION_NONE,
    WIFI_ACTION_POWER_ON,
    WIFI_ACTION_POWER_OFF,
    WIFI_ACTION_CONNECT,
    WIFI_ACTION_FORGET,
    WIFI_ACTION_CLEAR,
} settings_wifi_action_t;

typedef struct settings_wifi_state
{
    app_ui_page_t page;
    app_ui_pull_refresh_t pull;
    lv_obj_t *online_switch;
    lv_obj_t *status_value;
    lv_obj_t *attempt_name;
    lv_obj_t *attempt_name_row;
    lv_obj_t *attempt_progress;
    lv_obj_t *attempt_progress_row;
    lv_obj_t *notice;
    lv_obj_t *current;
    lv_obj_t *nearby;
    lv_obj_t *scan_hint;
    lv_obj_t *scan_list;
    lv_obj_t *saved_list;
    lv_obj_t *forget_group;
    lv_obj_t *sheet;
    lv_timer_t *timer;
    event_bus_sub_handle_t subscription;
    connectivity_manager_scan_snapshot_t scan;
    connectivity_manager_profile_snapshot_t profiles;
    connectivity_manager_profile_info_t selected;
    uint64_t selected_generation;
    connectivity_manager_operation_id_t operation;
    connectivity_manager_operation_id_t scan_operation;
    uint32_t operation_started;
    uint32_t scan_started;
    uint32_t notice_started;
    uint64_t expired_scan_generation;
    settings_wifi_action_t action;
    app_wifi_list_t list;
    char connected[CONNECTIVITY_MANAGER_SSID_MAX_BYTES + 1U];
    connectivity_manager_security_t connected_security;
    uint32_t ip;
    bool online;
    bool mounted;
    bool scan_failed;
    bool scan_canceled;
    bool scan_running;
    bool initialized;
    bool has_notice;
} settings_wifi_state_t;

_Static_assert(sizeof(settings_wifi_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Wi-Fi page state exceeds the lifecycle arena slot");

static void _wifi_refresh(settings_wifi_state_t *state);
static void _wifi_scan(settings_wifi_state_t *state);

static void _wifi_display_notice(settings_wifi_state_t *state, const char *text, app_ui_status_t style)
{
    lv_obj_set_hidden(state->notice, text == NULL);
    if (text != NULL)
    {
        app_ui_set_status_text(state->notice, text, style);
    }
}

static void _wifi_notice(settings_wifi_state_t *state, const char *text, app_ui_status_t style)
{
    state->has_notice = text != NULL;
    state->notice_started = lv_tick_get();
    _wifi_display_notice(state, text, style);
}

static void _wifi_open_credentials(settings_wifi_state_t *state, const char *ssid,
                                   connectivity_manager_security_t security)
{
    const esp_err_t result = app_wifi_credentials_open(app_manager_get_active_app_id(), ssid, security);
    if (result == ESP_ERR_NOT_SUPPORTED)
    {
        _wifi_notice(state, "不支持该网络的加密方式", APP_UI_STATUS_WARNING);
    }
    else if (result != ESP_OK)
    {
        _wifi_notice(state, "无法打开输入页面", APP_UI_STATUS_ERROR);
    }
}

static void _wifi_manual(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    if (state->online)
    {
        _wifi_open_credentials(state, NULL, CONNECTIVITY_MANAGER_SECURITY_PERSONAL);
    }
}

static void _wifi_track(settings_wifi_state_t *state, settings_wifi_action_t action,
                        esp_err_t result, connectivity_manager_operation_id_t operation)
{
    if (result != ESP_OK)
    {
        _wifi_notice(state, "请求提交失败，请重试", APP_UI_STATUS_ERROR);
        return;
    }
    state->action = action;
    state->operation = operation;
    state->operation_started = lv_tick_get();
    const char *text = action == WIFI_ACTION_CONNECT ? "正在连接…" :
                       action == WIFI_ACTION_FORGET || action == WIFI_ACTION_CLEAR ?
                       "正在删除…" : NULL;
    _wifi_notice(state, text, APP_UI_STATUS_ACCENT);
}

static void _wifi_settle(settings_wifi_state_t *state,
                         const connectivity_manager_status_snapshot_t *status)
{
    if (!status->operation_complete || state->operation == 0U ||
            state->operation != status->operation_id)
    {
        return;
    }
    const settings_wifi_action_t action = state->action;
    state->action = WIFI_ACTION_NONE;
    state->operation = 0U;
    const bool deletion = action == WIFI_ACTION_FORGET || action == WIFI_ACTION_CLEAR;
    const char *warning = action == WIFI_ACTION_CONNECT ? app_wifi_link_warning(status, true) : NULL;
    if (status->operation_canceled)
    {
        _wifi_notice(state, "操作已取消", APP_UI_STATUS_NEUTRAL);
    }
    else if (deletion && status->last_error == ESP_ERR_INVALID_STATE &&
             status->failure == CONNECTIVITY_MANAGER_FAILURE_NONE)
    {
        _wifi_notice(state, "网络列表已变化，请重新选择", APP_UI_STATUS_WARNING);
    }
    else if (warning != NULL)
    {
        _wifi_notice(state, warning, APP_UI_STATUS_WARNING);
    }
    else if (action == WIFI_ACTION_POWER_OFF && status->failure == CONNECTIVITY_MANAGER_FAILURE_STORAGE &&
             !status->wifi_enabled)
    {
        _wifi_notice(state, "Wi-Fi 已关闭，但设置未保存", APP_UI_STATUS_WARNING);
    }
    else if (status->last_error != ESP_OK)
    {
        _wifi_notice(state, deletion ? "删除失败，请重试" :
                     app_wifi_failure(status->failure), APP_UI_STATUS_ERROR);
    }
    else
    {
        _wifi_notice(state, deletion ? "已删除" : NULL, APP_UI_STATUS_SUCCESS);
        if (action == WIFI_ACTION_POWER_ON && !status->saved_profile &&
                status->wifi_enabled)
        {
            _wifi_scan(state);
        }
    }
}

static void _wifi_power(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    const bool on = lv_obj_has_state(state->online_switch, LV_STATE_CHECKED);
    connectivity_manager_operation_id_t operation = 0U;
    const esp_err_t result = on ? connectivity_manager_request_wifi_power_on(&operation) :
                             connectivity_manager_request_wifi_disable(&operation);
    _wifi_track(state, on ? WIFI_ACTION_POWER_ON : WIFI_ACTION_POWER_OFF, result, operation);
    _wifi_refresh(state);
}

static void _wifi_dismiss(settings_wifi_state_t *state)
{
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _wifi_cancel(lv_event_t *event)
{
    _wifi_dismiss(lv_event_get_user_data(event));
}

static bool _wifi_selection_valid(settings_wifi_state_t *state, bool all)
{
    connectivity_manager_profile_snapshot_t profiles;
    if (connectivity_manager_get_profiles(&profiles) == ESP_OK &&
            profiles.generation == state->selected_generation)
    {
        if (all)
        {
            return profiles.count > 0U;
        }
        for (uint8_t index = 0U; index < profiles.count; ++index)
        {
            const connectivity_manager_profile_info_t *profile = &profiles.profiles[index];
            if (profile->security == state->selected.security &&
                    strcmp(profile->ssid, state->selected.ssid) == 0)
            {
                return true;
            }
        }
    }
    _wifi_notice(state, "网络列表已变化，请重新选择", APP_UI_STATUS_WARNING);
    return false;
}

static void _wifi_connect(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    _wifi_dismiss(state);
    if (!state->online || !_wifi_selection_valid(state, false))
    {
        return;
    }
    connectivity_manager_operation_id_t operation = 0U;
    const esp_err_t result = connectivity_manager_request_connect_network(
                                 state->selected.ssid, state->selected.ssid_length, &operation);
    _wifi_track(state, WIFI_ACTION_CONNECT, result, operation);
}

static void _wifi_edit(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    _wifi_dismiss(state);
    if (state->online && _wifi_selection_valid(state, false))
    {
        _wifi_open_credentials(state, state->selected.ssid, state->selected.security);
    }
}

static void _wifi_delete_one(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    _wifi_dismiss(state);
    if (!_wifi_selection_valid(state, false))
    {
        return;
    }
    connectivity_manager_operation_id_t operation = 0U;
    const esp_err_t result = connectivity_manager_request_forget_network_if_current(
                                 state->selected.ssid, state->selected.ssid_length,
                                 state->selected_generation, &operation);
    _wifi_track(state, WIFI_ACTION_FORGET, result, operation);
}

static void _wifi_delete_all(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    _wifi_dismiss(state);
    if (!_wifi_selection_valid(state, true))
    {
        return;
    }
    connectivity_manager_operation_id_t operation = 0U;
    const esp_err_t result = connectivity_manager_request_forget_if_current(
                                 state->selected_generation, &operation);
    _wifi_track(state, WIFI_ACTION_CLEAR, result, operation);
}

static void _wifi_confirm(settings_wifi_state_t *state, const char *title, const char *message,
                          lv_event_cb_t callback)
{
    state->sheet = app_ui_sheet_open(state->page.root, title, message);
    if (state->sheet != NULL)
    {
        app_ui_sheet_add_action(state->sheet, "删除", true, callback, state);
        app_ui_sheet_add_action(state->sheet, "取消", false, _wifi_cancel, state);
    }
}

static void _wifi_forget(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    _wifi_dismiss(state);
    char message[112];
    const bool current = strcmp(state->connected, state->selected.ssid) == 0 &&
                         state->selected.security == state->connected_security;
    (void)snprintf(message, sizeof(message), current ?
                   "断开并删除网络“%s”？" : "删除已保存的网络“%s”？", state->selected.ssid);
    _wifi_confirm(state, "忘记此网络", message, _wifi_delete_one);
}

static void _wifi_clear(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    state->selected_generation = state->profiles.generation;
    char message[96];
    (void)snprintf(message, sizeof(message), "删除全部 %u 个已保存网络并关闭 Wi-Fi？",
                   (unsigned)state->profiles.count);
    _wifi_confirm(state, "清除所有已保存网络", message, _wifi_delete_all);
}

static void _wifi_row(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    const size_t key = (size_t)(uintptr_t)lv_obj_get_user_data(lv_event_get_current_target(event));
    if (key >= CONNECTIVITY_MANAGER_MAX_PROFILES)
    {
        const size_t index = key - CONNECTIVITY_MANAGER_MAX_PROFILES;
        if (state->online && index < state->scan.record_count)
        {
            const connectivity_manager_scan_record_t *record = &state->scan.records[index];
            _wifi_open_credentials(state, record->ssid, record->security);
        }
        return;
    }
    if (key >= state->profiles.count)
    {
        return;
    }
    state->selected = state->profiles.profiles[key];
    state->selected_generation = state->profiles.generation;
    state->sheet = app_ui_sheet_open(state->page.root, "管理网络", state->selected.ssid);
    if (state->sheet == NULL)
    {
        return;
    }
    if (state->online && state->list.connected_index != key)
    {
        app_ui_sheet_add_action(state->sheet, "连接", false, _wifi_connect, state);
    }
    if (state->online && state->selected.security == CONNECTIVITY_MANAGER_SECURITY_PERSONAL)
    {
        app_ui_sheet_add_action(state->sheet, "修改密码", false, _wifi_edit, state);
    }
    app_ui_sheet_add_action(state->sheet, "忘记此网络", true, _wifi_forget, state);
    app_ui_sheet_add_action(state->sheet, "取消", false, _wifi_cancel, state);
}

static void _wifi_add_row(settings_wifi_state_t *state, lv_obj_t *group,
                          const char *ssid, const char *detail, size_t key, app_ui_status_t style)
{
    lv_obj_t *row = app_ui_group_add_network(group, ssid, detail, style, _wifi_row, state);
    if (row != NULL)
    {
        lv_obj_set_user_data(row, (void *)(uintptr_t)key);
    }
}

static const char *_wifi_security(connectivity_manager_security_t security)
{
    return security == CONNECTIVITY_MANAGER_SECURITY_OPEN ? "开放" :
           security == CONNECTIVITY_MANAGER_SECURITY_PERSONAL ? "加密" : "不支持";
}

static void _wifi_render_lists(settings_wifi_state_t *state)
{
    lv_obj_clean(state->current);
    lv_obj_clean(state->scan_list);
    lv_obj_clean(state->saved_list);
    const connectivity_manager_scan_snapshot_t empty = {0};
    state->list = app_wifi_merge(state->online ? &state->scan : &empty, &state->profiles,
                                 state->connected, state->connected_security);
    const bool linked = state->connected[0] != '\0';
    lv_obj_set_hidden(state->current, !linked);
    if (linked)
    {
        const uint32_t ip = state->ip;
        char detail[64];
        (void)snprintf(detail, sizeof(detail), "IP 地址  %u.%u.%u.%u",
                       (unsigned)(ip & 255U), (unsigned)((ip >> 8) & 255U),
                       (unsigned)((ip >> 16) & 255U), (unsigned)(ip >> 24));
        if (state->list.connected_index != UINT8_MAX)
        {
            _wifi_add_row(state, state->current, state->connected, detail,
                          state->list.connected_index, APP_UI_STATUS_SUCCESS);
        }
        else
        {
            (void)app_ui_group_add_network(state->current, state->connected, detail,
                                           APP_UI_STATUS_SUCCESS, NULL, NULL);
        }
    }
    lv_obj_set_hidden(state->nearby, !state->online);
    lv_obj_t *group = state->list.nearby ? app_ui_group_create(state->scan_list) : NULL;
    for (uint8_t index = 0U; index < state->scan.record_count; ++index)
    {
        if ((state->list.nearby & (1U << index)) == 0U)
        {
            continue;
        }
        const connectivity_manager_scan_record_t *record = &state->scan.records[index];
        const uint8_t profile = state->list.saved_index[index];
        const bool saved = profile != UINT8_MAX;
        char detail[64];
        (void)snprintf(detail, sizeof(detail), "%s%s · %s", saved ? "已保存 · " : "",
                       _wifi_security(record->security),
                       record->rssi >= -60 ? "信号强" : record->rssi >= -75 ? "信号良好" : "信号较弱");
        _wifi_add_row(state, group, record->ssid, detail,
                      saved ? profile : CONNECTIVITY_MANAGER_MAX_PROFILES + index,
                      saved ? APP_UI_STATUS_ACCENT : APP_UI_STATUS_NEUTRAL);
    }
    if (state->list.remaining || state->profiles.count == 0U)
    {
        app_ui_add_section(state->saved_list, state->online ? "其他已保存网络" : "已保存网络");
    }
    if (state->profiles.count == 0U)
    {
        app_ui_add_body_label(state->saved_list, "尚未保存任何网络");
    }
    group = state->list.remaining ? app_ui_group_create(state->saved_list) : NULL;
    for (uint8_t index = 0U; index < state->profiles.count; ++index)
    {
        if (state->list.remaining & (1U << index))
        {
            const connectivity_manager_profile_info_t *info = &state->profiles.profiles[index];
            _wifi_add_row(state, group, info->ssid, _wifi_security(info->security), index,
                          APP_UI_STATUS_NEUTRAL);
        }
    }
    lv_obj_set_hidden(state->forget_group, state->profiles.count == 0U);
}

static void _wifi_render_status(settings_wifi_state_t *state,
                                const connectivity_manager_status_snapshot_t *status)
{
    const bool powering = state->action == WIFI_ACTION_POWER_ON ||
                          state->action == WIFI_ACTION_POWER_OFF;
    if (!powering)
    {
        if (state->online)
        {
            lv_obj_add_state(state->online_switch, LV_STATE_CHECKED);
        }
        else
        {
            lv_obj_remove_state(state->online_switch, LV_STATE_CHECKED);
        }
    }
    lv_obj_t *row = lv_obj_get_parent(state->online_switch);
    if (status->available && !powering)
    {
        lv_obj_remove_state(row, LV_STATE_DISABLED);
        lv_obj_remove_state(state->online_switch, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_add_state(row, LV_STATE_DISABLED);
        lv_obj_add_state(state->online_switch, LV_STATE_DISABLED);
    }
    const char *summary = app_wifi_summary(status);
    char countdown[48];
    if (status->recovery_waiting)
    {
        (void)snprintf(countdown, sizeof(countdown), status->recovery_closing ?
                       "%u 秒后自动关闭" : "%u 秒后重试",
                       (unsigned)((status->retry_delay_ms + 999U) / 1000U));
        summary = countdown;
    }
    app_ui_set_status_text(state->status_value, summary,
                           !status->available ? APP_UI_STATUS_ERROR :
                           state->ip && !status->profile_persisted ? APP_UI_STATUS_WARNING :
                           state->ip ? APP_UI_STATUS_SUCCESS :
                           state->online ? APP_UI_STATUS_ACCENT : APP_UI_STATUS_NEUTRAL);
    const bool sweeping = status->attempt_total && status->attempt_ordinal &&
                          status->attempt_index < state->profiles.count;
    const bool connecting = status->state == CONNECTIVITY_MANAGER_STATE_CONNECTING ||
                            status->state == CONNECTIVITY_MANAGER_STATE_WAITING_IP;
    lv_obj_set_hidden(state->attempt_name_row, !sweeping && !connecting);
    lv_obj_set_hidden(state->attempt_progress_row, !sweeping);
    app_ui_label_set_text_if(state->attempt_name, sweeping || connecting ? status->attempt_ssid : "");
    if (sweeping)
    {
        char counter[16];
        (void)snprintf(counter, sizeof(counter), "%u/%u", (unsigned)status->attempt_ordinal,
                       (unsigned)status->attempt_total);
        app_ui_label_set_text_if(state->attempt_progress, counter);
    }
    if (state->action != WIFI_ACTION_NONE || state->has_notice)
    {
        return;
    }
    const char *notice = NULL;
    if (status->radio_idle_timeout && !status->wifi_enabled)
    {
        notice = status->failure == CONNECTIVITY_MANAGER_FAILURE_STORAGE ?
                 "Wi-Fi 已关闭，但设置未保存" : "长时间未连接，Wi-Fi 已自动关闭";
    }
    else if (state->ip || status->failure == CONNECTIVITY_MANAGER_FAILURE_STORAGE)
    {
        notice = app_wifi_link_warning(status, false);
        if (notice == NULL && !state->ip && state->online)
        {
            notice = app_wifi_failure(status->failure);
        }
    }
    else if (state->online && !state->ip && status->failure != CONNECTIVITY_MANAGER_FAILURE_NONE &&
             (status->state == CONNECTIVITY_MANAGER_STATE_IDLE ||
              status->failure == CONNECTIVITY_MANAGER_FAILURE_AUTHENTICATION))
    {
        notice = app_wifi_failure(status->failure);
    }
    _wifi_display_notice(state, notice, APP_UI_STATUS_WARNING);
}

static void _wifi_scan_result(settings_wifi_state_t *state,
                              const connectivity_manager_scan_snapshot_t *scan)
{
    if (state->scan_operation == 0U)
    {
        return;
    }
    const bool done = !scan->running && scan->operation_id == state->scan_operation;
    if (!done && lv_tick_get() - state->scan_started < WIFI_SCAN_WAIT_MS)
    {
        return;
    }
    if (!done)
    {
        state->expired_scan_generation = scan->generation;
        (void)connectivity_manager_cancel(state->scan_operation);
        _wifi_notice(state, "扫描超时，请重试", APP_UI_STATUS_WARNING);
    }
    state->scan_operation = 0U;
    app_ui_pull_refresh_set_refreshing(&state->pull, false);
}

static void _wifi_sync_action(settings_wifi_state_t *state,
                              const connectivity_manager_status_snapshot_t *status)
{
    _wifi_settle(state, status);
    const settings_wifi_action_t action = state->action;
    if (action == WIFI_ACTION_NONE)
    {
        return;
    }
    const bool powering = action == WIFI_ACTION_POWER_ON || action == WIFI_ACTION_POWER_OFF;
    const uint32_t timeout = powering ? WIFI_POWER_WAIT_MS : APP_WIFI_CREDENTIALS_CONNECT_TIMEOUT_MS;
    if (lv_tick_get() - state->operation_started < timeout)
    {
        return;
    }
    state->action = WIFI_ACTION_NONE;
    state->operation = 0U;
    _wifi_notice(state, "操作超时，请检查当前状态", APP_UI_STATUS_WARNING);
}

static void _wifi_refresh_snapshot(settings_wifi_state_t *state,
                                   const connectivity_manager_status_snapshot_t *event)
{
    connectivity_manager_status_snapshot_t status = {0};
    (void)connectivity_manager_get_status(&status);
    const bool online = status.available && status.wifi_enabled && !status.manual_hold;
    const uint32_t ip = online && status.state == CONNECTIVITY_MANAGER_STATE_IP_READY ?
                        status.ipv4_address : 0U;
    const char *connected = ip != 0U ? status.connected_ssid : "";
    bool changed = !state->initialized || state->online != online || ip != state->ip ||
                   strcmp(connected, state->connected) != 0 ||
                   state->connected_security != status.connected_security;
    if (state->action == WIFI_ACTION_NONE && state->has_notice &&
            (lv_tick_get() - state->notice_started >= WIFI_NOTICE_MS ||
             (changed && (ip != 0U || status.radio_idle_timeout))))
    {
        _wifi_notice(state, NULL, APP_UI_STATUS_NEUTRAL);
    }
    if (event != NULL)
    {
        _wifi_settle(state, event);
    }
    _wifi_sync_action(state, &status);
    state->connected_security = status.connected_security;
    state->ip = ip;
    state->online = online;
    (void)snprintf(state->connected, sizeof(state->connected), "%s", connected);
    connectivity_manager_profile_snapshot_t profiles;
    if (connectivity_manager_get_profiles(&profiles) == ESP_OK &&
            profiles.generation != state->profiles.generation)
    {
        state->profiles = profiles;
        changed = true;
    }
    connectivity_manager_scan_snapshot_t scan = {0};
    const bool have_scan = connectivity_manager_get_scan_snapshot(&scan) == ESP_OK;
    _wifi_scan_result(state, &scan);
    if (have_scan)
    {
        state->scan_running = scan.running && scan.generation != state->expired_scan_generation;
        state->scan_canceled = scan.operation_canceled;
        state->scan_failed = (scan.running && !state->scan_running) ||
                             (scan.last_error != ESP_OK && !scan.operation_canceled &&
                              (scan.operation_id != 0U || scan.last_error != ESP_ERR_INVALID_STATE));
        if (!scan.running && scan.last_error == ESP_OK && scan.generation != state->scan.generation)
        {
            state->scan = scan;
            changed = true;
        }
    }
    if (changed)
    {
        _wifi_render_lists(state);
        state->initialized = true;
    }
    _wifi_render_status(state, &status);
    const bool busy = state->scan_running || state->scan_operation != 0U;
    const bool cached = state->scan.record_count != 0U;
    char hint[64];
    (void)snprintf(hint, sizeof(hint), "发现 %u 个%s网络", (unsigned)state->scan.record_count,
                   state->scan.truncated ? "以上" : "");
    app_ui_set_status_text(state->scan_hint, busy ? "正在扫描附近网络…" :
                           state->scan_canceled ? (cached ? "扫描已取消，显示上次结果" : "扫描已取消") :
                           state->scan_failed ? (cached ? "扫描失败，显示上次结果" : "扫描失败，请重试") :
                           state->scan.record_count ? hint : "未发现网络，可重新扫描",
                           busy ? APP_UI_STATUS_ACCENT : state->scan_failed ?
                           APP_UI_STATUS_WARNING : APP_UI_STATUS_NEUTRAL);
}

static void _wifi_refresh(settings_wifi_state_t *state)
{
    _wifi_refresh_snapshot(state, NULL);
}

static void _wifi_scan(settings_wifi_state_t *state)
{
    connectivity_manager_status_snapshot_t status;
    if (connectivity_manager_get_status(&status) != ESP_OK || !status.wifi_enabled ||
            status.manual_hold || !status.available)
    {
        app_ui_pull_refresh_set_refreshing(&state->pull, false);
        return;
    }
    if (state->scan_operation != 0U || state->scan_running)
    {
        app_ui_pull_refresh_set_refreshing(&state->pull, false);
        return;
    }
    if (connectivity_manager_request_scan(&state->scan_operation) != ESP_OK)
    {
        _wifi_notice(state, "扫描请求提交失败", APP_UI_STATUS_ERROR);
        app_ui_pull_refresh_set_refreshing(&state->pull, false);
    }
    else
    {
        state->scan_started = lv_tick_get();
        if (state->action == WIFI_ACTION_NONE)
        {
            _wifi_notice(state, NULL, APP_UI_STATUS_NEUTRAL);
        }
        app_ui_set_status_text(state->scan_hint, "正在扫描附近网络…", APP_UI_STATUS_ACCENT);
    }
}

static void _wifi_rescan(lv_event_t *event)
{
    _wifi_scan(lv_event_get_user_data(event));
}

static void _wifi_pull_refresh(void *user_data)
{
    _wifi_scan(user_data);
}

static void _wifi_timer(lv_timer_t *timer)
{
    _wifi_refresh(lv_timer_get_user_data(timer));
}

static void _wifi_event(event_bus_msg_id_t message_id, uint32_t subtype,
                        const void *payload, size_t size, void *user_data)
{
    settings_wifi_state_t *state = user_data;
    if (!state->mounted || message_id != CONNECTIVITY_MANAGER_MSG || payload == NULL)
    {
        return;
    }
    if (subtype == CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT)
    {
        connectivity_manager_status_snapshot_t status;
        if (connectivity_manager_decode_status(payload, size, &status))
        {
            _wifi_refresh_snapshot(state, &status);
        }
        return;
    }
    else if (subtype == CONNECTIVITY_MANAGER_MSG_SUB_TYPE_SCAN_SNAPSHOT &&
             size == sizeof(connectivity_manager_scan_snapshot_t))
    {
        _wifi_scan_result(state, payload);
    }
    _wifi_refresh(state);
}

static lv_obj_t *_wifi_column(lv_obj_t *parent)
{
    lv_obj_t *column = lv_obj_create(parent);
    lv_obj_remove_style_all(column);
    lv_obj_set_width(column, LV_PCT(100));
    lv_obj_set_height(column, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(column, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(column, false);
    return column;
}

static void _wifi_mount(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "Wi-Fi", true);
    lv_obj_t *content = state->page.content;
    lv_obj_t *info = app_ui_group_create(content);
    app_ui_group_add_switch(info, "Wi-Fi 开关", NULL, _wifi_power, state, &state->online_switch);
    app_ui_group_add_value(info, "状态", "读取中", &state->status_value);
    state->current = _wifi_column(info);
    state->attempt_name = settings_ui_add_detail(info, "正在尝试", "");
    state->attempt_name_row = lv_obj_get_parent(lv_obj_get_parent(state->attempt_name));
    state->attempt_progress = settings_ui_add_detail(info, "尝试进度", "");
    state->attempt_progress_row = lv_obj_get_parent(lv_obj_get_parent(state->attempt_progress));
    state->notice = app_ui_add_body_label(content, "");
    lv_obj_set_hidden(state->notice, true);
    state->nearby = _wifi_column(content);
    lv_obj_t *nearby_header = lv_obj_create(state->nearby);
    lv_obj_remove_style_all(nearby_header);
    lv_obj_set_width(nearby_header, LV_PCT(100));
    lv_obj_set_height(nearby_header, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(nearby_header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(nearby_header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(nearby_header, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(nearby_header, false);
    lv_obj_t *nearby_text = lv_obj_create(nearby_header);
    lv_obj_remove_style_all(nearby_text);
    lv_obj_set_width(nearby_text, 0);
    lv_obj_set_flex_grow(nearby_text, 1);
    lv_obj_set_height(nearby_text, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(nearby_text, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(nearby_text, 0, 0);
    app_ui_make_passive(nearby_text, false);
    lv_obj_t *nearby_title = app_ui_add_section(nearby_text, "附近网络");
    lv_obj_set_style_pad_top(nearby_title, 0, 0);
    lv_obj_set_style_pad_left(nearby_title, 0, 0);
    state->scan_hint = app_ui_add_body_label(nearby_text, "读取中");
    lv_obj_set_style_text_font(state->scan_hint, app_ui_font(APP_THEME_FONT_SMALL), 0);
    (void)app_ui_icon_button_create(nearby_header, APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH,
                                    APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _wifi_rescan,
                                    state);
    (void)app_ui_icon_button_create(nearby_header, APP_IMAGE_UI_PLUS, LV_SYMBOL_PLUS,
                                    APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _wifi_manual,
                                    state);
    state->scan_list = _wifi_column(state->nearby);
    state->saved_list = _wifi_column(content);
    state->forget_group = app_ui_group_create(content);
    app_ui_group_add_danger(state->forget_group, LV_SYMBOL_TRASH, "清除全部网络",
                            NULL, _wifi_clear, state);
    state->timer = app_ui_timer_create_passive(_wifi_timer, 1000U, state);
    app_ui_pull_refresh_attach(&state->pull, &state->page, _wifi_pull_refresh, state);
    state->mounted = true;
    _wifi_refresh(state);
}

static void _wifi_resume(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    app_ui_pull_refresh_resume(&state->pull);
    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
    }
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        const esp_err_t result = event_bus_subscribe(CONNECTIVITY_MANAGER_MSG,
            EVENT_BUS_SUB_TYPE_ANY, _wifi_event, state,
            EVENT_BUS_DISPATCH_UI, &state->subscription);
        if (result != ESP_OK)
        {
            LOG_W("Wi-Fi snapshot subscription failed: %d", (int)result);
        }
    }
    _wifi_refresh(state);
}

static esp_err_t _wifi_pause(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        const esp_err_t result = event_bus_unsubscribe(state->subscription);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND)
        {
            return result;
        }
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    app_ui_pull_refresh_pause(&state->pull);
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    return ESP_OK;
}

static void _wifi_unmount(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
    }
    app_ui_pull_refresh_detach(&state->pull);
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_settings_wifi_ops =
{
    .mount = _wifi_mount,
    .resume = _wifi_resume,
    .pause = _wifi_pause,
    .unmount = _wifi_unmount,
};

const app_manager_page_definition_t settings_wifi_page_definition =
{
    .ops = &s_settings_wifi_ops,
    .memory_size = sizeof(settings_wifi_state_t),
};
