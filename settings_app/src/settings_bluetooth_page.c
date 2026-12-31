#define DBG_TAG "settings_bluetooth"
#include "mt_log.h"

#include "settings_app_internal.h"
#include "apps_device_link_window.h"
#include "event_bus.h"

#if defined(MT_PRODUCT_HAS_BT_HEADSET)
    #include "bt_headset_service.h"
#endif

#define SETTINGS_BT_WINDOW_TOTAL_MS APPS_DEVICE_LINK_WINDOW_TOTAL_MS

typedef struct settings_bluetooth_state
{
    app_ui_page_t page;
    lv_obj_t *switch_group;
    lv_obj_t *enable_switch;
    lv_obj_t *status_value;
    lv_obj_t *detail_label;
#if defined(MT_PRODUCT_HAS_BT_HEADSET)
    lv_obj_t *headset_value;
    lv_obj_t *repair_hint;
#endif
    lv_obj_t *action_group;
    lv_obj_t *pair_command;
    apps_pair_window_t window;
    lv_obj_t *instruction;
    lv_obj_t *pair_panel;
    lv_obj_t *ring_row;
    lv_obj_t *ring;
    lv_obj_t *passkey_label;
    lv_obj_t *confirm_row;
    lv_obj_t *danger_group;
    lv_obj_t *unbind_action;
    lv_obj_t *unbind_status;
    lv_obj_t *confirm_sheet;
    lv_timer_t *refresh_timer;
    event_bus_sub_handle_t subscription;
    device_link_confirmation_token_t token;
    uint64_t rendered_generation;
    bool unbind_requested;
} settings_bluetooth_state_t;

_Static_assert(sizeof(settings_bluetooth_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Bluetooth page state exceeds the lifecycle arena slot");

static void _bluetooth_scrub_confirmation(settings_bluetooth_state_t *state)
{
    state->token = 0U;
    if (state->passkey_label != NULL)
    {
        lv_label_set_text(state->passkey_label, "");
        lv_obj_set_hidden(state->passkey_label, true);
    }
    if (state->confirm_row != NULL)
    {
        lv_obj_set_hidden(state->confirm_row, true);
    }
}

static const char *_bluetooth_status_text(
    const device_link_service_status_t *status)
{
    if (!status->available)
    {
        return "不可用";
    }
    if (status->transitioning)
    {
        return "切换中";
    }
    if (status->policy_error != ESP_OK)
    {
        return "切换失败";
    }
    if (status->revoke_pending)
    {
        return "解绑中";
    }
    if (!status->enabled)
    {
        return "已关闭";
    }
    if (status->bound)
    {
        if (status->recovery_pending)
        {
            return "正在恢复";
        }
        if (status->client_connected && !status->authenticated)
        {
            return "正在验证";
        }
        return status->authenticated ? "已连接" : "已绑定";
    }
    if (status->binding_unknown)
    {
        return "待确认";
    }
    if (status->active)
    {
        return "配对窗口开启";
    }
    return "未绑定";
}

static void _bluetooth_render(settings_bluetooth_state_t *state,
                              const device_link_service_status_t *status)
{
    const device_link_service_status_t unavailable = {0};
    if (!status->available)
    {
        status = &unavailable;
        memset(&state->window, 0, sizeof(state->window));
        state->unbind_requested = false;
        if (state->confirm_sheet != NULL)
        {
            app_ui_sheet_dismiss(state->confirm_sheet);
            state->confirm_sheet = NULL;
        }
    }
    const char *progress = apps_pair_window_observe(&state->window, status);
    const bool toggle_locked = !status->available || status->transitioning;
    const bool target = status->transitioning ?
                        status->desired_enabled : status->enabled;

    if (toggle_locked)
    {
        lv_obj_add_state(state->enable_switch, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_remove_state(state->enable_switch, LV_STATE_DISABLED);
    }
    if (lv_obj_has_state(state->enable_switch, LV_STATE_CHECKED) != target)
    {
        if (target)
        {
            lv_obj_add_state(state->enable_switch, LV_STATE_CHECKED);
        }
        else
        {
            lv_obj_remove_state(state->enable_switch, LV_STATE_CHECKED);
        }
    }

    app_ui_status_t status_kind = APP_UI_STATUS_NEUTRAL;
    if (!status->available)
    {
        status_kind = APP_UI_STATUS_ERROR;
    }
    else if (status->transitioning)
    {
        status_kind = APP_UI_STATUS_ACCENT;
    }
    else if (status->policy_error != ESP_OK)
    {
        status_kind = APP_UI_STATUS_ERROR;
    }
    else if (status->revoke_pending || status->recovery_pending ||
             (status->client_connected && !status->authenticated))
    {
        status_kind = APP_UI_STATUS_ACCENT;
    }
    else if (status->bound && status->enabled)
    {
        status_kind = APP_UI_STATUS_SUCCESS;
    }
    else if (status->active || status->pending_confirmation)
    {
        status_kind = APP_UI_STATUS_ACCENT;
    }
    app_ui_set_status_text(state->status_value, _bluetooth_status_text(status), status_kind);

    const bool confirmation = status->pending_confirmation &&
                              status->confirmation_token != 0U;
    const bool pairing = status->active && status->enabled && status->window_remaining_ms > 0U;

    lv_label_set_text(state->instruction, confirmation ? "核对手机上的数字后确认" : "在手机上选择此设备");
    if (confirmation)
    {
        char passkey[8];
        state->token = status->confirmation_token;
        (void)snprintf(passkey, sizeof(passkey), "%06u",
                       (unsigned)(status->numeric_comparison % 1000000U));
        lv_label_set_text(state->passkey_label, passkey);
        lv_obj_set_hidden(state->passkey_label, false);
        lv_obj_set_hidden(state->ring_row, true);
        lv_obj_set_hidden(state->confirm_row, false);
        if (!pairing)
        {
            app_ui_set_status_text(state->detail_label, "数字不同请拒绝", APP_UI_STATUS_ACCENT);
        }
    }
    else
    {
        _bluetooth_scrub_confirmation(state);
        if (pairing)
        {
            lv_obj_set_hidden(state->ring_row, false);
            uint32_t clamped = status->window_remaining_ms;
            if (clamped > SETTINGS_BT_WINDOW_TOTAL_MS)
            {
                clamped = SETTINGS_BT_WINDOW_TOTAL_MS;
            }
            const uint32_t span =
                360U * clamped / SETTINGS_BT_WINDOW_TOTAL_MS;
            lv_obj_set_style_arc_opa(state->ring,
                                     span > 0U ? LV_OPA_COVER : LV_OPA_TRANSP,
                                     LV_PART_INDICATOR);
            if (span > 0U)
            {
                lv_arc_set_angles(state->ring, 0, (lv_value_precise_t)span);
            }
        }
        else
        {
            app_ui_set_status_text(state->detail_label,
                                   !status->available ? "蓝牙不可用" :
                                   status->revoke_pending ? (status->enabled ?
                                           "正在解除绑定" : "开启蓝牙完成解绑") :
                                   status->binding_unknown ? "开启蓝牙查看绑定" :
                                   status->recovery_pending ? "等待手机重连" :
                                   status->authenticated ? "手机已连接" :
                                   status->bound && status->client_connected ? "等待手机验证" :
                                   status->repair_needed && !status->bound ? "手机需重新配对" :
                                   !status->bound ? "尚无配对" :
                                   status->enabled ? "手机可随时连接" : "已绑定，已暂停连接",
                                   APP_UI_STATUS_NEUTRAL);
            lv_obj_set_hidden(state->ring_row, true);
        }
    }

    if (pairing)
    {
        char detail[48];
        const uint32_t seconds = status->window_remaining_ms / 1000U;
        const char *label = confirmation ? "窗口剩余" :
                            status->client_connected ? "已连接" : "等待连接";
        (void)snprintf(detail, sizeof(detail), "%s · %u:%02u", label,
                       (unsigned)(seconds / 60U), (unsigned)(seconds % 60U));
        app_ui_set_status_text(state->detail_label, detail, APP_UI_STATUS_NEUTRAL);
    }

    lv_obj_set_hidden(state->pair_panel, !(pairing || confirmation));
    lv_obj_set_hidden(lv_obj_get_parent(state->enable_switch),
                      confirmation || pairing);
    lv_obj_set_hidden(state->action_group, !status->available || confirmation || pairing || status->bound ||
                      status->revoke_pending || status->binding_unknown);
#if defined(MT_PRODUCT_HAS_BT_HEADSET)
    const bool enabled = status->enabled && !toggle_locked;
    lv_obj_set_hidden(state->repair_hint, !enabled || !status->repair_needed || status->bound ||
                      confirmation || pairing);
    lv_obj_t *link = lv_obj_get_parent(state->headset_value);
    lv_obj_set_hidden(link, !enabled || confirmation || pairing);
    bt_headset_status_t headset;
    const bool connected = enabled && bt_headset_is_busy() &&
                           bt_headset_get_status(&headset) == ESP_OK && headset.state == BT_HEADSET_CONNECTED;
    app_ui_set_status_text(state->headset_value, connected ? "已连接" : "音乐输出",
                           connected ? APP_UI_STATUS_SUCCESS : APP_UI_STATUS_NEUTRAL);
#endif
    lv_obj_set_hidden(state->danger_group, confirmation || pairing || !status->bound);
    if (!status->available || status->revoke_pending || status->transitioning)
    {
        lv_obj_add_state(state->unbind_action, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_remove_state(state->unbind_action, LV_STATE_DISABLED);
    }
    const bool failed = status->revoke_error != ESP_OK;
    const bool completed = state->unbind_requested && !status->revoke_pending &&
                           !status->bound && !status->binding_unknown;
    lv_obj_set_hidden(state->unbind_status, !(failed || completed) || confirmation || pairing);
    if (failed || completed)
    {
        app_ui_set_status_text(state->unbind_status,
                               failed ? (status->revoke_pending ? "解绑未完成，请重启" : "解绑失败，请重试") :
                               "已解除绑定", failed ? APP_UI_STATUS_ERROR : APP_UI_STATUS_SUCCESS);
    }
    if (!status->revoke_pending && status->bound)
    {
        state->unbind_requested = false;
    }

    if (progress != NULL && !confirmation && !status->revoke_pending)
    {
        app_ui_set_status_text(state->detail_label, progress,
                               state->window.phase == APPS_PAIR_FAILED ? APP_UI_STATUS_ERROR : APP_UI_STATUS_ACCENT);
    }
    if (status->available && !status->bound && !status->transitioning &&
            state->window.phase != APPS_PAIR_OPENING)
    {
        lv_obj_remove_state(state->pair_command, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_add_state(state->pair_command, LV_STATE_DISABLED);
    }
}

static void _bluetooth_refresh(settings_bluetooth_state_t *state)
{
    device_link_service_status_t status;
    if (device_link_service_get_status(&status) == ESP_OK)
    {
        state->rendered_generation = status.generation;
    }
    else
    {
        memset(&status, 0, sizeof(status));
    }
    _bluetooth_render(state, &status);
}

static void _bluetooth_timer(lv_timer_t *timer)
{
    settings_bluetooth_state_t *state = lv_timer_get_user_data(timer);
    _bluetooth_refresh(state);
}

static void _bluetooth_event(event_bus_msg_id_t msg_id, uint32_t sub_type,
                             const void *payload, size_t payload_size,
                             void *user_data)
{
    settings_bluetooth_state_t *state = user_data;
    if (msg_id != DEVICE_LINK_SERVICE_MSG ||
            sub_type != DEVICE_LINK_SERVICE_MSG_SUB_TYPE_STATUS ||
            payload == NULL ||
            payload_size != sizeof(device_link_service_status_t) ||
            state->page.root == NULL)
    {
        return;
    }
    const device_link_service_status_t *status = payload;
    if (status->generation <= state->rendered_generation)
    {
        return;
    }
    state->rendered_generation = status->generation;
    _bluetooth_render(state, status);
}

static void _bluetooth_enable_event(lv_event_t *event)
{
    settings_bluetooth_state_t *state = lv_event_get_user_data(event);
    const bool enable = lv_obj_has_state(state->enable_switch, LV_STATE_CHECKED);
    device_link_service_status_t status;

    if (device_link_service_get_status(&status) != ESP_OK ||
            status.transitioning)
    {
        _bluetooth_refresh(state);
        return;
    }
    /* The service records the target and converges on its worker; the status
       event drives the transition and the policy error. */
    (void)apps_pair_window_cancel(&state->window);
    const esp_err_t result = device_link_service_set_enabled(enable, 0U);

    _bluetooth_refresh(state);
    if (result != ESP_OK)
    {
        app_ui_set_status_text(state->status_value, "切换失败", APP_UI_STATUS_ERROR);
    }
}

static void _bluetooth_pair_event(lv_event_t *event)
{
    settings_bluetooth_state_t *state = lv_event_get_user_data(event);
    state->unbind_requested = false;
    apps_pair_window_begin(&state->window);
    _bluetooth_refresh(state);
}

static void _bluetooth_apply_confirmation(settings_bluetooth_state_t *state,
        bool accept)
{
    const device_link_confirmation_token_t token = state->token;
    if (token == 0U)
    {
        return;
    }
    if (device_link_service_confirm_binding(token, accept) != ESP_OK)
    {
        app_ui_set_status_text(state->detail_label, "确认提交失败，请重试",
                               APP_UI_STATUS_ERROR);
        return;
    }
    _bluetooth_scrub_confirmation(state);
    _bluetooth_refresh(state);
}

static void _bluetooth_confirm_event(lv_event_t *event)
{
    _bluetooth_apply_confirmation(lv_event_get_user_data(event), true);
}

static void _bluetooth_deny_event(lv_event_t *event)
{
    _bluetooth_apply_confirmation(lv_event_get_user_data(event), false);
}

static void _bluetooth_unbind_confirm(lv_event_t *event);
static void _bluetooth_unbind_cancel(lv_event_t *event);

static void _bluetooth_unbind_event(lv_event_t *event)
{
    settings_bluetooth_state_t *state = lv_event_get_user_data(event);
    device_link_service_status_t status;
    if (device_link_service_get_status(&status) != ESP_OK || !status.bound ||
            status.revoke_pending || status.transitioning)
    {
        return;
    }
    state->confirm_sheet = app_ui_sheet_open(state->page.root, "解除绑定",
        "清除与当前手机的配对，之后需要重新配对？");
    if (state->confirm_sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->confirm_sheet, "解除绑定", true,
                                  _bluetooth_unbind_confirm, state);
    (void)app_ui_sheet_add_action(state->confirm_sheet, "取消", false,
                                  _bluetooth_unbind_cancel, state);
}

static void _bluetooth_unbind_cancel(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_bluetooth_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    app_ui_sheet_dismiss(state->confirm_sheet);
    state->confirm_sheet = NULL;
}

static void _bluetooth_unbind_confirm(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_bluetooth_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    const esp_err_t result = device_link_service_revoke_binding();
    state->unbind_requested = result == ESP_OK;
    if (result != ESP_OK)
    {
        app_ui_toast_show(state->page.root, "解绑失败，请重试");
    }
    app_ui_sheet_dismiss(state->confirm_sheet);
    state->confirm_sheet = NULL;
    _bluetooth_refresh(state);
}

static void _bluetooth_mount(const app_manager_page_context_t *context)
{
    settings_bluetooth_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    app_ui_page_create(&state->page, "蓝牙", true);

    /* The passkey panel is the page's single focal block: instruction, code,
     * then a thin countdown ring that only occupies space while the window is
     * open. It sits above the fold in every pairing state. */
    state->pair_panel = lv_obj_create(state->page.content);
    lv_obj_remove_style_all(state->pair_panel);
    lv_obj_set_width(state->pair_panel, LV_PCT(100));
    lv_obj_set_height(state->pair_panel, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(state->pair_panel,
                              lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(state->pair_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(state->pair_panel, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_pad_all(state->pair_panel, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(state->pair_panel, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(state->pair_panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(state->pair_panel, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(state->pair_panel, false);

    lv_obj_t *instruction = lv_label_create(state->pair_panel);
    lv_obj_set_style_text_color(instruction, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_obj_set_style_text_font(instruction, app_ui_font(APP_THEME_FONT_SMALL), 0);
    state->instruction = instruction;

    state->passkey_label = lv_label_create(state->pair_panel);
    lv_obj_set_width(state->passkey_label, LV_PCT(100));
    lv_obj_set_style_text_align(state->passkey_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(state->passkey_label,
                                lv_color_hex(APP_UI_COLOR_RAIN), 0);
    lv_obj_set_style_text_font(state->passkey_label,
                               app_ui_font(APP_THEME_FONT_HUGE), 0);
    lv_label_set_text(state->passkey_label, "");

    state->ring_row = lv_obj_create(state->pair_panel);
    lv_obj_remove_style_all(state->ring_row);
    lv_obj_set_width(state->ring_row, LV_PCT(100));
    lv_obj_set_height(state->ring_row, 48);
    lv_obj_set_flex_flow(state->ring_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state->ring_row, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(state->ring_row, false);
    state->ring = app_ui_ring_create(state->ring_row, 48, 4,
                                     APP_UI_COLOR_TRACK);
    lv_obj_set_hidden(state->ring_row, true);
    lv_obj_set_hidden(state->pair_panel, true);

    state->confirm_row = app_ui_button_row_create(state->page.content,
        APP_UI_BUTTON_HEIGHT);
    lv_obj_t *confirm = app_ui_button_create(state->confirm_row, "确认",
        _bluetooth_confirm_event, state);
    if (confirm != NULL)
    {
        app_ui_button_set_kind(confirm, APP_UI_BUTTON_PRIMARY);
    }
    (void)app_ui_button_create(state->confirm_row, "拒绝",
                               _bluetooth_deny_event, state);
    lv_obj_set_hidden(state->confirm_row, true);

    state->switch_group = app_ui_group_create(state->page.content);
    (void)app_ui_group_add_switch(state->switch_group, "蓝牙开关",
                                  "关闭后暂停连接",
                                  _bluetooth_enable_event, state,
                                  &state->enable_switch);
    (void)app_ui_group_add_value(state->switch_group, "状态", "读取中",
                                 &state->status_value);
    state->detail_label = settings_ui_add_detail(state->switch_group, "详情", "");

#if defined(MT_PRODUCT_HAS_BT_HEADSET)
    state->headset_value = settings_ui_add_link(state->switch_group, APP_IMAGE_UI_BLUETOOTH,
        LV_SYMBOL_BLUETOOTH, "蓝牙耳机", SETTINGS_PAGE_HEADSET);
    state->repair_hint = app_ui_add_body_label(state->page.content,
        "请先在手机上取消与 MT 的配对");
#endif

    state->action_group = app_ui_group_create(state->page.content);
    state->pair_command = app_ui_group_add_command_image(
                              state->action_group, APP_IMAGE_UI_BLUETOOTH, LV_SYMBOL_BLUETOOTH,
                              "配对手机", "开启蓝牙并等待连接",
                              _bluetooth_pair_event, state);

    state->danger_group = app_ui_group_create(state->page.content);
    state->unbind_action = app_ui_group_add_danger(
                               state->danger_group, LV_SYMBOL_TRASH, "解除绑定",
                               NULL, _bluetooth_unbind_event, state);
    state->unbind_status = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_hidden(state->unbind_status, true);

    state->refresh_timer = app_ui_timer_create_passive(_bluetooth_timer, 1000U,
        state);
    _bluetooth_refresh(state);
}

static void _bluetooth_resume(const app_manager_page_context_t *context)
{
    settings_bluetooth_state_t *state = context->state;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        if (event_bus_subscribe(DEVICE_LINK_SERVICE_MSG,
                                DEVICE_LINK_SERVICE_MSG_SUB_TYPE_STATUS,
                                _bluetooth_event, state, EVENT_BUS_DISPATCH_UI,
                                &state->subscription) != ESP_OK)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
        }
    }
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    state->rendered_generation = 0U;
    _bluetooth_refresh(state);
}

static esp_err_t _bluetooth_pause(const app_manager_page_context_t *context)
{
    settings_bluetooth_state_t *state = context->state;
    const esp_err_t close_result = apps_pair_window_cancel(&state->window);
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        const esp_err_t result = event_bus_unsubscribe(state->subscription);
        if (result == ESP_OK || result == ESP_ERR_NOT_FOUND)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
        }
        else
        {
            return result;
        }
    }
    return close_result;
}

static void _bluetooth_unmount(const app_manager_page_context_t *context)
{
    settings_bluetooth_state_t *state = context->state;
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        (void)event_bus_unsubscribe(state->subscription);
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    (void)apps_pair_window_cancel(&state->window);
    state->instruction = NULL;
    app_ui_page_destroy(&state->page);
    state->enable_switch = NULL;
    state->status_value = NULL;
    state->detail_label = NULL;
    state->action_group = NULL;
    state->pair_command = NULL;
    state->pair_panel = NULL;
    state->ring_row = NULL;
    state->ring = NULL;
    state->passkey_label = NULL;
    state->confirm_row = NULL;
    state->danger_group = NULL;
    state->unbind_action = NULL;
    state->unbind_status = NULL;
    state->confirm_sheet = NULL;
}

static const app_manager_page_ops_t s_settings_bluetooth_ops =
{
    .mount = _bluetooth_mount,
    .resume = _bluetooth_resume,
    .pause = _bluetooth_pause,
    .unmount = _bluetooth_unmount,
};

const app_manager_page_definition_t settings_bluetooth_page_definition =
{
    .ops = &s_settings_bluetooth_ops,
    .memory_size = sizeof(settings_bluetooth_state_t),
};
