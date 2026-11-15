#define DBG_TAG "settings_wifi"

/* The worker applies toggle requests asynchronously; the switches hold the
 * user's intent until the snapshot catches up, and a wall-clock deadline
 * (not refresh ticks) bounds the wait. */
#define SETTINGS_WIFI_PENDING_MS 3000U
#include "mt_log.h"

#include "settings_app_internal.h"
#include "settings_wifi_settle.h"
#include "settings_wifi_credentials.h"

typedef struct settings_wifi_state
{
    app_ui_page_t page;
    lv_obj_t *online_switch;
    lv_obj_t *status_value;
    lv_obj_t *ssid_value;
    lv_obj_t *ip_value;
    lv_obj_t *attempt_value;
    lv_obj_t *attempt_row;
    lv_obj_t *attempt_network;
    lv_obj_t *attempt_network_row;
    lv_obj_t *forget_action;
    lv_obj_t *forget_status;
    lv_obj_t *scan_hint;
    lv_obj_t *scan_list;
    lv_obj_t *saved_list;
    lv_obj_t *confirm_sheet;
    lv_timer_t *refresh_timer;
    connectivity_manager_scan_snapshot_t scan;
    connectivity_manager_profile_snapshot_t profiles;
    uint64_t rendered_scan_generation;
    uint64_t rendered_profile_generation;
    size_t confirm_removal;
    bool confirm_removal_valid;
    bool online_pending;
    connectivity_manager_operation_id_t online_operation;
    uint32_t online_started;
    uint32_t online_deadline;
} settings_wifi_state_t;

_Static_assert(sizeof(settings_wifi_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Wi-Fi page state exceeds the lifecycle arena slot");

/* Single retained Wi-Fi page instance; the pull state lives outside the page
 * arena to keep the slot under APP_MANAGER_PAGE_STATE_BYTES. */
static app_ui_pull_refresh_t s_wifi_page_pull;

static const char *_wifi_state_text(
    const connectivity_manager_status_snapshot_t *status)
{
    if (status->manual_hold)
    {
        return "已关闭";
    }
    switch (status->state)
    {
    case CONNECTIVITY_MANAGER_STATE_IP_READY:
        return "已连接";
    case CONNECTIVITY_MANAGER_STATE_CONNECTING:
    case CONNECTIVITY_MANAGER_STATE_WAITING_IP:
        return "连接中";
    case CONNECTIVITY_MANAGER_STATE_SCANNING:
        return "扫描已保存网络";
    case CONNECTIVITY_MANAGER_STATE_RETRY_WAIT:
        return "重试中";
    default:
        return "未连接";
    }
}

/* Report which saved network the running sweep is on and how far it will go, so
 * a fallback is visible instead of looking like one slow attempt against the
 * selected profile. The network and the counter get their own rows: an SSID alone
 * can reach 32 bytes, which would overflow one row together with the counter. */
static void _wifi_render_attempt(
    settings_wifi_state_t *state,
    const connectivity_manager_status_snapshot_t *status)
{
    /* The row marks that a sweep is running at all, which also covers the first
     * candidate: the network row alone cannot say whether one attempt is in
     * flight or several are being walked. */
    const bool sweeping = status->attempt_total > 0U &&
                          status->attempt_ordinal > 0U &&
                          status->attempt_ordinal <= status->attempt_total &&
                          status->attempt_index < state->profiles.count;

    lv_obj_set_hidden(state->attempt_row, !sweeping);
    lv_obj_set_hidden(state->attempt_network_row, !sweeping);
    if (!sweeping)
    {
        return;
    }
    const connectivity_manager_profile_info_t *info =
        &state->profiles.profiles[status->attempt_index];
    char counter[16];

    (void)snprintf(counter, sizeof(counter), "%u/%u",
                   (unsigned)status->attempt_ordinal,
                   (unsigned)status->attempt_total);
    lv_label_set_text(state->attempt_network, info->ssid);
    lv_label_set_text(state->attempt_value, counter);
}

static void _wifi_render_status(
    settings_wifi_state_t *state,
    const connectivity_manager_status_snapshot_t *status)
{
    const bool connected = status->state == CONNECTIVITY_MANAGER_STATE_IP_READY;
    app_ui_set_status_text(state->status_value, _wifi_state_text(status),
                           connected ? APP_UI_STATUS_SUCCESS :
                           (status->manual_hold ? APP_UI_STATUS_NEUTRAL :
                            APP_UI_STATUS_ACCENT));
    lv_label_set_text(state->ssid_value,
                      status->ssid[0] != '\0' ? status->ssid : "--");
    if (connected)
    {
        const uint32_t ip = status->ipv4_address;
        lv_label_set_text_fmt(state->ip_value, "%u.%u.%u.%u",
                              (unsigned)(ip & 0xFFU),
                              (unsigned)((ip >> 8) & 0xFFU),
                              (unsigned)((ip >> 16) & 0xFFU),
                              (unsigned)((ip >> 24) & 0xFFU));
    }
    else
    {
        lv_label_set_text(state->ip_value, "--");
    }
    _wifi_render_attempt(state, status);
    const bool switch_on = status->wifi_enabled && !status->manual_hold;
    if (!state->online_pending &&
            lv_obj_has_state(state->online_switch, LV_STATE_CHECKED) !=
            switch_on)
    {
        if (switch_on)
        {
            lv_obj_add_state(state->online_switch, LV_STATE_CHECKED);
        }
        else
        {
            lv_obj_remove_state(state->online_switch, LV_STATE_CHECKED);
        }
    }
}

static void _wifi_open_credentials(settings_wifi_state_t *state,
                                   const char *ssid,
                                   connectivity_manager_security_t security)
{
    settings_wifi_credentials_target_t target;
    if (!settings_wifi_credentials_target_from_scan(ssid, (uint8_t)security,
            &target))
    {
        return;
    }
    app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_SETTINGS,
        .page_id = SETTINGS_PAGE_WIFI_CREDENTIALS,
        .has_arguments = true,
        .arguments =
        {
            .version = APP_MANAGER_TYPED_BLOB_VERSION,
            .type = SETTINGS_WIFI_CREDENTIALS_ARG_TYPE,
            .size = sizeof(target),
        },
        .transition = {.effect = APP_MANAGER_TRANSITION_DEFAULT},
    };
    memcpy(request.arguments.payload, &target, sizeof(target));
    if (app_manager_navigate_async(&request, NULL, NULL) != ESP_OK)
    {
        app_ui_set_status_text(state->scan_hint, "无法打开输入页面",
                               APP_UI_STATUS_ERROR);
    }
}

static void _wifi_manual_event(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_CLICKED || state == NULL)
    {
        return;
    }
    const app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_SETTINGS,
        .page_id = SETTINGS_PAGE_WIFI_CREDENTIALS,
        .has_arguments = false,
        .transition = {.effect = APP_MANAGER_TRANSITION_DEFAULT},
    };
    if (app_manager_navigate_async(&request, NULL, NULL) != ESP_OK)
    {
        app_ui_set_status_text(state->scan_hint, "无法打开输入页面",
                               APP_UI_STATUS_ERROR);
    }
}

static void _wifi_row_event(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_CLICKED || state == NULL)
    {
        return;
    }
    const size_t index = (size_t)(uintptr_t)lv_obj_get_user_data(
                             lv_event_get_target(event));
    if (index >= state->scan.record_count)
    {
        return;
    }
    const connectivity_manager_scan_record_t *record = &state->scan.records[index];
    if (!record->saved)
    {
        if (record->security == CONNECTIVITY_MANAGER_SECURITY_OPEN ||
                record->security == CONNECTIVITY_MANAGER_SECURITY_PERSONAL)
        {
            _wifi_open_credentials(state, record->ssid, record->security);
        }
        else
        {
            app_ui_set_status_text(state->scan_hint, "该网络加密方式不支持",
                                   APP_UI_STATUS_WARNING);
        }
        return;
    }
    /* Scan rows address one network; the selected profile must be the clicked
     * one, not whichever entry happened to be active. */
    connectivity_manager_operation_id_t op = 0U;
    if (connectivity_manager_request_connect_network(
                record->ssid, strlen(record->ssid), &op) == ESP_OK)
    {
        app_ui_set_status_text(state->scan_hint, "正在连接已保存网络",
                               APP_UI_STATUS_ACCENT);
    }
    else
    {
        app_ui_set_status_text(state->scan_hint, "连接请求提交失败",
                               APP_UI_STATUS_ERROR);
    }
}

static void _wifi_forget_confirm(lv_event_t *event);
static void _wifi_forget_cancel(lv_event_t *event);

/* Row user data packs the profile index so one handler serves every entry. */
static void _wifi_saved_row_event(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_CLICKED || state == NULL)
    {
        return;
    }
    const size_t index = (size_t)(uintptr_t)lv_obj_get_user_data(
                             lv_event_get_target(event));
    if (index >= state->profiles.count)
    {
        return;
    }
    const connectivity_manager_profile_info_t *info =
        &state->profiles.profiles[index];
    char message[96];

    if (info->active)
    {
        (void)snprintf(message, sizeof(message),
                       "断开并删除保存的网络“%s”？", info->ssid);
    }
    else
    {
        (void)snprintf(message, sizeof(message),
                       "删除保存的网络“%s”？", info->ssid);
    }
    state->confirm_sheet = app_ui_sheet_open(state->page.root, "删除网络",
        message);
    if (state->confirm_sheet == NULL)
    {
        return;
    }
    state->confirm_removal = index;
    state->confirm_removal_valid = true;
    (void)app_ui_sheet_add_action(state->confirm_sheet, "删除", true,
                                  _wifi_forget_confirm, state);
    (void)app_ui_sheet_add_action(state->confirm_sheet, "取消", false,
                                  _wifi_forget_cancel, state);
}

static void _wifi_render_saved(settings_wifi_state_t *state)
{
    lv_obj_clean(state->saved_list);
    if (state->profiles.count == 0U)
    {
        lv_obj_t *empty = app_ui_add_body_label(state->saved_list,
                                                "尚未保存任何网络");
        lv_obj_set_width(empty, LV_PCT(100));
        lv_obj_set_style_text_color(empty, lv_color_hex(APP_UI_COLOR_MUTED), 0);
        return;
    }
    for (size_t index = 0U; index < state->profiles.count; ++index)
    {
        const connectivity_manager_profile_info_t *info =
            &state->profiles.profiles[index];
        lv_obj_t *row = lv_button_create(state->saved_list);
        app_ui_click_only(row);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, LV_SIZE_CONTENT);
        lv_obj_set_style_min_height(row, APP_UI_ROW_HEIGHT, 0);
        lv_obj_set_style_radius(row, APP_UI_RADIUS_CARD, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                                  LV_STATE_PRESSED);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_set_style_pad_left(row, 16, 0);
        lv_obj_set_style_pad_right(row, 14, 0);
        lv_obj_set_style_pad_top(row, 8, 0);
        lv_obj_set_style_pad_bottom(row, 8, 0);
        lv_obj_set_style_pad_row(row, 2, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_user_data(row, (void *)(uintptr_t)index);
        lv_obj_add_event_cb(row, _wifi_saved_row_event, LV_EVENT_CLICKED, state);

        lv_obj_t *name = lv_label_create(row);
        lv_obj_set_width(name, LV_PCT(100));
        lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
        lv_obj_set_style_text_font(name,
                                   app_ui_font(APP_THEME_FONT_SMALL), 0);
        lv_label_set_text(name, info->ssid);

        char detail[40];
        const char *sec = info->security == CONNECTIVITY_MANAGER_SECURITY_OPEN ?
                          "开放" :
                          (info->security ==
                           CONNECTIVITY_MANAGER_SECURITY_PERSONAL ?
                           "加密" : "不支持");
        (void)snprintf(detail, sizeof(detail), "%s%s", sec,
                       info->active ? " 当前" : "");
        lv_obj_t *note = lv_label_create(row);
        lv_obj_set_width(note, LV_PCT(100));
        lv_obj_set_style_text_color(note,
                                    lv_color_hex(info->active ?
                                            APP_UI_COLOR_RAIN : APP_UI_COLOR_MUTED),
                                    0);
        lv_obj_set_style_text_font(note, app_ui_font(APP_THEME_FONT_BODY), 0);
        lv_label_set_text(note, detail);
    }
}

static void _wifi_render_scan(settings_wifi_state_t *state)
{
    lv_obj_clean(state->scan_list);
    app_ui_pull_refresh_set_refreshing(&s_wifi_page_pull, false);
    if (state->scan.record_count == 0U)
    {
        return;
    }
    for (size_t index = 0U; index < state->scan.record_count; ++index)
    {
        const connectivity_manager_scan_record_t *record =
            &state->scan.records[index];
        lv_obj_t *row = lv_button_create(state->scan_list);
        app_ui_click_only(row);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, LV_SIZE_CONTENT);
        lv_obj_set_style_min_height(row, APP_UI_ROW_HEIGHT, 0);
        lv_obj_set_style_radius(row, APP_UI_RADIUS_CARD, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                                  LV_STATE_PRESSED);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_set_style_pad_left(row, 16, 0);
        lv_obj_set_style_pad_right(row, 14, 0);
        lv_obj_set_style_pad_top(row, 6, 0);
        lv_obj_set_style_pad_bottom(row, 6, 0);
        lv_obj_set_style_pad_row(row, 2, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_user_data(row, (void *)(uintptr_t)index);
        lv_obj_add_event_cb(row, _wifi_row_event, LV_EVENT_CLICKED, state);

        lv_obj_t *name = lv_label_create(row);
        lv_obj_set_width(name, LV_PCT(100));
        lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_TEXT), 0);
        lv_obj_set_style_text_font(name,
                                   app_ui_font(APP_THEME_FONT_SMALL), 0);
        lv_label_set_text(name, record->ssid);

        char detail[40];
        const char *sec = record->security ==
                          CONNECTIVITY_MANAGER_SECURITY_OPEN ? "开放" :
                          (record->security ==
                           CONNECTIVITY_MANAGER_SECURITY_PERSONAL ? "加密" : "不支持");
        (void)snprintf(detail, sizeof(detail), "%s%s %d", sec,
                       record->saved ? " 已保存" : "", (int)record->rssi);
        lv_obj_t *info = lv_label_create(row);
        lv_obj_set_width(info, LV_PCT(100));
        lv_obj_set_style_text_color(info,
                                    lv_color_hex(record->saved ?
                                            APP_UI_COLOR_RAIN : APP_UI_COLOR_MUTED),
                                    0);
        lv_obj_set_style_text_font(info, app_ui_font(APP_THEME_FONT_BODY), 0);
        lv_label_set_text(info, detail);
    }
}

static const char *_wifi_failure_text(
    connectivity_manager_failure_t failure)
{
    switch (failure)
    {
    case CONNECTIVITY_MANAGER_FAILURE_AUTHENTICATION:
        return "密码错误";
    case CONNECTIVITY_MANAGER_FAILURE_AP_NOT_FOUND:
        return "未找到网络";
    case CONNECTIVITY_MANAGER_FAILURE_ASSOCIATION_TIMEOUT:
    case CONNECTIVITY_MANAGER_FAILURE_DHCP_TIMEOUT:
        return "连接超时";
    case CONNECTIVITY_MANAGER_FAILURE_LINK_LOST:
        return "连接中断";
    case CONNECTIVITY_MANAGER_FAILURE_RADIO_UNAVAILABLE:
        return "Wi-Fi 不可用";
    case CONNECTIVITY_MANAGER_FAILURE_STORAGE:
        return "保存失败";
    case CONNECTIVITY_MANAGER_FAILURE_NONE:
    case CONNECTIVITY_MANAGER_FAILURE_CONFLICT:
    case CONNECTIVITY_MANAGER_FAILURE_INTERNAL:
    default:
        return "连接失败";
    }
}

static void _wifi_settle_pending(settings_wifi_state_t *state,
                                 const connectivity_manager_status_snapshot_t
                                 *status)
{
    const bool terminal_matches = state->online_pending &&
                                  state->online_operation != 0U &&
                                  status->operation_id ==
                                  state->online_operation &&
                                  status->operation_complete;
    const bool deadline_reached =
        (int32_t)(lv_tick_get() - state->online_deadline) >= 0;
    const settings_wifi_settle_result_t result = settings_wifi_settle_result(
            state->online_pending, terminal_matches,
            status->last_error == ESP_OK, deadline_reached);

    switch (result)
    {
    case SETTINGS_WIFI_SETTLE_APPLIED:
        state->online_pending = false;
        break;
    case SETTINGS_WIFI_SETTLE_FAILED:
        state->online_pending = false;
        {
            char detail[64];
            const bool radio_off =
                !status->wifi_enabled &&
                status->failure != CONNECTIVITY_MANAGER_FAILURE_RADIO_UNAVAILABLE;
            (void)snprintf(detail, sizeof(detail), "%s%s",
                           _wifi_failure_text(status->failure),
                           radio_off ? "，Wi-Fi 已关闭" : "");
            lv_obj_set_hidden(state->forget_status, false);
            app_ui_set_status_text(state->forget_status, detail,
                                   APP_UI_STATUS_ERROR);
        }
        break;
    case SETTINGS_WIFI_SETTLE_TIMEOUT:
        state->online_pending = false;
        lv_obj_set_hidden(state->forget_status, false);
        app_ui_set_status_text(state->forget_status,
                               "Wi-Fi 开关设置未生效",
                               APP_UI_STATUS_ERROR);
        break;
    case SETTINGS_WIFI_SETTLE_WAIT:
    case SETTINGS_WIFI_SETTLE_NONE:
    default:
        break;
    }
}

static void _wifi_refresh(settings_wifi_state_t *state)
{
    /* The saved-network list is read before the status is rendered: the status
     * render names the network the current sweep is on, which it looks up in
     * this list. */
    connectivity_manager_profile_snapshot_t profiles;
    if (connectivity_manager_get_profiles(&profiles) == ESP_OK &&
            profiles.generation != state->rendered_profile_generation)
    {
        state->rendered_profile_generation = profiles.generation;
        state->profiles = profiles;
        _wifi_render_saved(state);
    }
    connectivity_manager_status_snapshot_t status;
    if (connectivity_manager_get_status(&status) == ESP_OK)
    {
        _wifi_settle_pending(state, &status);
        _wifi_render_status(state, &status);
        if (settings_wifi_idle_timeout_notice(status.radio_idle_timeout,
                                              status.wifi_enabled,
                                              state->online_pending))
        {
            lv_obj_set_hidden(state->forget_status, false);
            app_ui_set_status_text(state->forget_status,
                                   "长时间未连接，Wi-Fi 已自动关闭",
                                   APP_UI_STATUS_WARNING);
        }
    }
    else
    {
        app_ui_set_status_text(state->status_value, "不可用",
                               APP_UI_STATUS_ERROR);
    }
    connectivity_manager_scan_snapshot_t scan;
    if (connectivity_manager_get_scan_snapshot(&scan) == ESP_OK)
    {
        if (scan.running)
        {
            app_ui_set_status_text(state->scan_hint, "正在扫描附近网络…",
                                   APP_UI_STATUS_ACCENT);
        }
        else if (scan.record_count == 0U)
        {
            app_ui_set_status_text(state->scan_hint,
                                   "未发现网络，可重新扫描",
                                   APP_UI_STATUS_NEUTRAL);
        }
        else
        {
            char hint[48];
            (void)snprintf(hint, sizeof(hint), "发现 %u 个网络%s",
                           (unsigned)scan.record_count,
                           scan.truncated ? "（仅显示前 5 个）" : "");
            app_ui_set_status_text(state->scan_hint, hint,
                                   APP_UI_STATUS_NEUTRAL);
        }
        if (scan.generation != state->rendered_scan_generation)
        {
            state->rendered_scan_generation = scan.generation;
            state->scan = scan;
            _wifi_render_scan(state);
        }
    }
}

static void _wifi_timer(lv_timer_t *timer)
{
    _wifi_refresh(lv_timer_get_user_data(timer));
}

static void _wifi_online_event(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    connectivity_manager_operation_id_t op = 0U;
    const bool on = lv_obj_has_state(state->online_switch, LV_STATE_CHECKED);
    esp_err_t result;
    if (on)
    {
        result = connectivity_manager_request_wifi_power_on(&op);
        connectivity_manager_status_snapshot_t status;
        /* With no saved network the switch only powers the radio; scan right
         * away so the user can pick a network without pressing refresh. */
        if (result == ESP_OK &&
                connectivity_manager_get_status(&status) == ESP_OK &&
                !status.saved_profile)
        {
            connectivity_manager_operation_id_t scan_op = 0U;
            (void)connectivity_manager_request_scan(&scan_op);
        }
    }
    else
    {
        result = connectivity_manager_request_wifi_disable(&op);
    }
    if (result == ESP_OK)
    {
        state->online_pending = true;
        state->online_operation = op;
        state->online_started = lv_tick_get();
        state->online_deadline = state->online_started +
                                 SETTINGS_WIFI_PENDING_MS;
        lv_obj_set_hidden(state->forget_status, true);
    }
    else
    {
        lv_obj_set_hidden(state->forget_status, false);
        app_ui_set_status_text(state->forget_status, "请求提交失败",
                               APP_UI_STATUS_ERROR);
    }
    _wifi_refresh(state);
}


static void _wifi_forget_confirm(lv_event_t *event);
static void _wifi_forget_cancel(lv_event_t *event);

static void _wifi_forget_event(lv_event_t *event)
{
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    connectivity_manager_status_snapshot_t status;
    if (connectivity_manager_get_status(&status) != ESP_OK ||
            !status.saved_profile)
    {
        lv_obj_set_hidden(state->forget_status, false);
        app_ui_set_status_text(state->forget_status, "当前没有已保存的网络",
                               APP_UI_STATUS_NEUTRAL);
        return;
    }
    char message[96];
    if (status.ssid[0] != '\0')
    {
        (void)snprintf(message, sizeof(message),
                       "清除保存的网络“%s”并断开连接？", status.ssid);
    }
    else
    {
        (void)snprintf(message, sizeof(message), "清除保存的网络并断开连接？");
    }
    state->confirm_sheet = app_ui_sheet_open(state->page.root, "忘记网络",
        message);
    if (state->confirm_sheet == NULL)
    {
        return;
    }
    state->confirm_removal_valid = false;
    (void)app_ui_sheet_add_action(state->confirm_sheet, "忘记", true,
                                  _wifi_forget_confirm, state);
    (void)app_ui_sheet_add_action(state->confirm_sheet, "取消", false,
                                  _wifi_forget_cancel, state);
}

static void _wifi_forget_cancel(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    app_ui_sheet_dismiss(state->confirm_sheet);
    state->confirm_sheet = NULL;
    state->confirm_removal_valid = false;
}

static void _wifi_forget_confirm(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_wifi_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    connectivity_manager_operation_id_t op = 0U;
    esp_err_t result;

    if (state->confirm_removal_valid &&
            state->confirm_removal < state->profiles.count)
    {
        const connectivity_manager_profile_info_t *info =
            &state->profiles.profiles[state->confirm_removal];

        result = connectivity_manager_request_forget_network(
                     info->ssid, strlen(info->ssid), &op);
    }
    else
    {
        result = connectivity_manager_request_forget(&op);
    }
    state->confirm_removal_valid = false;
    lv_obj_set_hidden(state->forget_status, false);
    app_ui_set_status_text(state->forget_status,
                           result == ESP_OK ? "已提交删除" : "操作失败",
                           result == ESP_OK ? APP_UI_STATUS_SUCCESS :
                           APP_UI_STATUS_ERROR);
    app_ui_sheet_dismiss(state->confirm_sheet);
    state->confirm_sheet = NULL;
    _wifi_refresh(state);
}

static void _wifi_request_rescan(settings_wifi_state_t *state)
{
    connectivity_manager_status_snapshot_t status;
    /* Scanning powers the radio, so refuse it while the switch is off instead
     * of leaving the page claiming "Wi-Fi off" with a live scan underneath. */
    if (connectivity_manager_get_status(&status) == ESP_OK &&
            !status.wifi_enabled)
    {
        app_ui_set_status_text(state->scan_hint, "请先打开 Wi-Fi 开关",
                               APP_UI_STATUS_NEUTRAL);
        app_ui_pull_refresh_set_refreshing(&s_wifi_page_pull, false);
        return;
    }
    connectivity_manager_operation_id_t op = 0U;
    if (connectivity_manager_request_scan(&op) == ESP_OK)
    {
        app_ui_set_status_text(state->scan_hint, "正在扫描附近网络…",
                               APP_UI_STATUS_ACCENT);
    }
    else
    {
        app_ui_set_status_text(state->scan_hint, "扫描请求提交失败",
                               APP_UI_STATUS_ERROR);
        app_ui_pull_refresh_set_refreshing(&s_wifi_page_pull, false);
    }
}

static void _wifi_rescan_event(lv_event_t *event)
{
    _wifi_request_rescan(lv_event_get_user_data(event));
}

static void _wifi_pull_refresh(void *user_data)
{
    _wifi_request_rescan(user_data);
}

static void _wifi_mount(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->rendered_scan_generation = UINT64_MAX;
    state->rendered_profile_generation = UINT64_MAX;
    app_ui_page_create(&state->page, "Wi-Fi", true);

    lv_obj_t *conn_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_switch(conn_group, "Wi-Fi 开关",
                                  "关闭后保持离线",
                                  _wifi_online_event, state,
                                  &state->online_switch);

    lv_obj_t *info_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_value(info_group, "状态", "读取中",
                                 &state->status_value);
    state->attempt_network_row = app_ui_group_add_value(info_group,
        "正在尝试", "--", &state->attempt_network);
    lv_obj_set_hidden(state->attempt_network_row, true);
    state->attempt_row = app_ui_group_add_value(info_group, "尝试进度", "--",
        &state->attempt_value);
    lv_obj_set_hidden(state->attempt_row, true);
    (void)app_ui_group_add_value(info_group, "网络", "--",
                                 &state->ssid_value);
    (void)app_ui_group_add_value(info_group, "IP 地址", "--",
                                 &state->ip_value);

    app_ui_add_section(state->page.content, "已保存网络");
    state->saved_list = lv_obj_create(state->page.content);
    lv_obj_remove_style_all(state->saved_list);
    lv_obj_set_width(state->saved_list, LV_PCT(100));
    lv_obj_set_height(state->saved_list, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(state->saved_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(state->saved_list, 8, 0);
    app_ui_make_passive(state->saved_list, false);

    lv_obj_t *danger_group = app_ui_group_create(state->page.content);
    state->forget_action = app_ui_group_add_danger(
                               danger_group, LV_SYMBOL_TRASH, "忘记网络",
                               "清除已保存的凭据", _wifi_forget_event,
                               state);
    state->forget_status = app_ui_add_body_label(state->page.content, " ");
    lv_obj_set_hidden(state->forget_status, true);

    app_ui_add_section(state->page.content, "可用网络");
    state->scan_hint = app_ui_add_body_label(state->page.content,
        "点击网络进行连接，或手动添加网络");
    (void)app_ui_add_command(state->page.content, LV_SYMBOL_REFRESH,
                             "重新扫描", NULL, _wifi_rescan_event, state);
    (void)app_ui_add_command(state->page.content, LV_SYMBOL_PLUS,
                             "手动添加网络", "输入可见或隐藏网络名称",
                             _wifi_manual_event, state);
    state->scan_list = lv_obj_create(state->page.content);
    lv_obj_remove_style_all(state->scan_list);
    lv_obj_set_width(state->scan_list, LV_PCT(100));
    lv_obj_set_height(state->scan_list, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(state->scan_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(state->scan_list, 8, 0);
    app_ui_make_passive(state->scan_list, false);

    state->refresh_timer = app_ui_timer_create_passive(_wifi_timer, 1000U,
        state);
    app_ui_pull_refresh_attach(&s_wifi_page_pull, &state->page,
                               _wifi_pull_refresh, state);
    _wifi_refresh(state);
}

static void _wifi_resume(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    app_ui_pull_refresh_resume(&s_wifi_page_pull);
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _wifi_refresh(state);
}

static esp_err_t _wifi_pause(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    app_ui_pull_refresh_pause(&s_wifi_page_pull);
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _wifi_unmount(const app_manager_page_context_t *context)
{
    settings_wifi_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_pull_refresh_detach(&s_wifi_page_pull);
    app_ui_page_destroy(&state->page);
    state->online_switch = NULL;
    state->status_value = NULL;
    state->ssid_value = NULL;
    state->ip_value = NULL;
    state->attempt_value = NULL;
    state->attempt_row = NULL;
    state->attempt_network = NULL;
    state->attempt_network_row = NULL;
    state->forget_action = NULL;
    state->forget_status = NULL;
    state->scan_hint = NULL;
    state->scan_list = NULL;
    state->saved_list = NULL;
    state->confirm_sheet = NULL;
    state->confirm_removal_valid = false;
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
