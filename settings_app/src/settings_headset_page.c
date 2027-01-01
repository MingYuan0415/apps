#define DBG_TAG "settings_headset"
#include "mt_log.h"

#include "settings_app_internal.h"

#if defined(MT_PRODUCT_HAS_BT_HEADSET)

#include "bt_headset_service.h"

typedef struct headset_page headset_page_t;

typedef struct headset_row
{
    headset_page_t *page;
    const bt_headset_device_t *device;
    bool saved;
} headset_row_t;

struct headset_page
{
    app_ui_page_t page;
    lv_obj_t *refresh;
    lv_obj_t *notice;
    lv_obj_t *saved_title;
    lv_obj_t *saved;
    lv_obj_t *nearby_title;
    lv_obj_t *nearby;
    lv_obj_t *sheet;
    lv_timer_t *timer;
    event_bus_sub_handle_t subscription;
    bt_headset_status_t status;
    bt_headset_address_t selected;
    headset_row_t current;
    headset_row_t rows[BT_HEADSET_SAVED_MAX + BT_HEADSET_NEARBY_MAX];
};

_Static_assert(sizeof(headset_page_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Headset page state exceeds the lifecycle arena slot");

static bool _selected(const headset_page_t *state, const bt_headset_address_t *address)
{
    return state->status.state != BT_HEADSET_IDLE &&
           memcmp(&state->status.target.address, address, sizeof(*address)) == 0;
}

static void _dismiss(headset_page_t *state)
{
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
}

static void _cancel(lv_event_t *event)
{
    _dismiss(lv_event_get_user_data(event));
}

static void _check(headset_page_t *state, esp_err_t result)
{
    if (result != ESP_OK)
    {
        app_ui_toast_show(state->page.root, "操作失败，请重试");
    }
}

static void _connect(lv_event_t *event)
{
    headset_page_t *state = lv_event_get_user_data(event);
    _dismiss(state);
    _check(state, bt_headset_connect(&state->selected));
}

static void _disconnect(lv_event_t *event)
{
    headset_page_t *state = lv_event_get_user_data(event);
    _dismiss(state);
    if (_selected(state, &state->selected))
    {
        _check(state, bt_headset_disconnect());
    }
}

static void _forget(lv_event_t *event)
{
    headset_page_t *state = lv_event_get_user_data(event);
    _dismiss(state);
    _check(state, bt_headset_forget(&state->selected));
}

static void _confirm_forget(lv_event_t *event)
{
    headset_page_t *state = lv_event_get_user_data(event);
    _dismiss(state);
    state->sheet = app_ui_sheet_open(state->page.root, "忽略此耳机？", "下次连接时需要重新配对。");
    if (state->sheet)
    {
        app_ui_sheet_add_action(state->sheet, "忽略", true, _forget, state);
        app_ui_sheet_add_action(state->sheet, "取消", false, _cancel, state);
    }
}

static const char *_device_name(const bt_headset_device_t *device)
{
    return device->name[0] ? device->name : "未命名耳机";
}

static void _choose(lv_event_t *event)
{
    const headset_row_t *row = lv_event_get_user_data(event);
    headset_page_t *state = row->page;
    const bool selected = _selected(state, &row->device->address);
    const bt_headset_state_t mode = state->status.state;
    if (!row->saved && !selected)
    {
        if (mode == BT_HEADSET_IDLE)
        {
            _check(state, bt_headset_connect(&row->device->address));
        }
        else
        {
            app_ui_toast_show(state->page.root, "请先断开当前耳机");
        }
        return;
    }

    state->selected = row->device->address;
    char detail[BT_HEADSET_NAME_BYTES + 64];
    const char *hint = !selected && mode != BT_HEADSET_IDLE ? "\n切换前请先断开当前耳机" : "";
    snprintf(detail, sizeof(detail), "%s · %02X:%02X%s", _device_name(row->device),
             state->selected.bytes[4], state->selected.bytes[5], hint);
    state->sheet = app_ui_sheet_open(state->page.root, "管理耳机", detail);
    if (!state->sheet)
    {
        return;
    }
    if (mode == BT_HEADSET_IDLE)
    {
        app_ui_sheet_add_action(state->sheet, "连接", false, _connect, state);
    }
    else if (selected && mode != BT_HEADSET_DISCONNECTING)
    {
        const char *action = mode == BT_HEADSET_CONNECTED ? "断开连接" : "停止连接";
        app_ui_sheet_add_action(state->sheet, action, false, _disconnect, state);
    }
    if (row->saved)
    {
        app_ui_sheet_add_action(state->sheet, "忽略此设备", true, _confirm_forget, state);
    }
    app_ui_sheet_add_action(state->sheet, "取消", false, _cancel, state);
}

static void _add_row(headset_page_t *state, headset_row_t *row, const bt_headset_device_t *device,
                     bool saved)
{
    *row = (headset_row_t)
    {
        .page = state, .device = device, .saved = saved
    };
    const uint8_t *address = device->address.bytes;
    const bt_headset_status_t *status = &state->status;
    const bool active = _selected(state, &device->address);
    char detail[56];
    app_ui_status_t color = APP_UI_STATUS_NEUTRAL;
    if (active)
    {
        color = APP_UI_STATUS_ACCENT;
        switch (status->state)
        {
        case BT_HEADSET_CONNECTED:
            color = APP_UI_STATUS_SUCCESS;
            snprintf(detail, sizeof(detail), "%s", saved ? "已连接 · 音乐输出" : "已连接 · 未保存");
            break;
        case BT_HEADSET_RECONNECTING:
            snprintf(detail, sizeof(detail), "正在重连 · 第 %u 次", status->attempt);
            break;
        case BT_HEADSET_DISCONNECTING:
            snprintf(detail, sizeof(detail), "正在断开");
            break;
        default:
            snprintf(detail, sizeof(detail), "正在连接");
            break;
        }
    }
    else
    {
        const char *action = saved ? "已配对" :
                             status->state == BT_HEADSET_IDLE ? "点按连接" : "未连接";
        snprintf(detail, sizeof(detail), "%s · %02X:%02X", action, address[4], address[5]);
    }
    lv_obj_t *group = saved || active ? state->saved : state->nearby;
    app_ui_group_add_network(group, _device_name(device), detail, color, _choose, row);
}

static const char *_notice(const bt_headset_status_t *status, bool unsaved)
{
    if (!status->enabled)
    {
        return "请返回蓝牙设置，开启蓝牙";
    }
    if (status->bond_cleanup_pending)
    {
        return "耳机配对信息待清理，空闲时自动重试";
    }
    switch (status->failed_operation)
    {
    case BT_HEADSET_OP_SCAN:
        return "搜索失败，请重新搜索";
    case BT_HEADSET_OP_CONNECT:
        return "连接失败，请确认耳机处于配对模式";
    case BT_HEADSET_OP_FORGET:
        return "忽略设备失败，请重试";
    case BT_HEADSET_OP_MEDIA:
        return "耳机播放失败，请重新播放";
    default:
        break;
    }
    if (status->failed_operation == BT_HEADSET_OP_SAVE || (unsaved && status->state == BT_HEADSET_CONNECTED))
    {
        return unsaved ? "保存失败，断开后需重新配对" : "耳机记录保存失败";
    }
    if (status->scanning)
    {
        return "正在搜索附近的耳机…请让耳机进入配对模式。";
    }
    if (status->state == BT_HEADSET_IDLE && !status->nearby_count)
    {
        return "未发现附近的耳机，请让耳机进入配对模式后重新搜索。";
    }
    return NULL;
}

static void _render(headset_page_t *state)
{
    const bt_headset_status_t *status = &state->status;
    /* A failed history write leaves the live peer outside the saved list.
     * Keep its controls across scans even if it stops advertising. */
    bool pin_target = status->enabled && status->state != BT_HEADSET_IDLE;
    for (unsigned i = 0; pin_target && i < status->saved_count; ++i)
    {
        pin_target = !_selected(state, &status->saved[i].address);
    }
    const bool can_scan = status->state == BT_HEADSET_IDLE || status->state == BT_HEADSET_CONNECTED;
    lv_obj_set_state(state->refresh, LV_STATE_DISABLED, !status->enabled || status->scanning || !can_scan);
    const char *notice = _notice(status, pin_target);
    lv_obj_set_hidden(state->notice, notice == NULL);
    if (notice)
    {
        const bool error = status->last_error != ESP_OK || (pin_target && status->state == BT_HEADSET_CONNECTED);
        app_ui_set_status_text(state->notice, notice, error ? APP_UI_STATUS_ERROR :
                               status->scanning ? APP_UI_STATUS_ACCENT : APP_UI_STATUS_NEUTRAL);
    }

    lv_obj_clean(state->saved);
    lv_obj_clean(state->nearby);
    if (pin_target)
    {
        _add_row(state, &state->current, &status->target, false);
    }
    for (unsigned i = 0; i < status->saved_count; ++i)
    {
        _add_row(state, &state->rows[i], &status->saved[i], true);
    }
    bool nearby = false;
    for (unsigned i = 0; i < status->nearby_count; ++i)
    {
        if (!_selected(state, &status->nearby[i].address))
        {
            _add_row(state, &state->rows[BT_HEADSET_SAVED_MAX + i], &status->nearby[i], false);
            nearby = true;
        }
    }
    const bool hide_saved = !status->enabled || (!status->saved_count && !pin_target);
    lv_obj_set_hidden(state->saved_title, hide_saved);
    lv_obj_set_hidden(state->saved, hide_saved);
    lv_obj_set_hidden(state->nearby_title, !status->enabled || !nearby);
    lv_obj_set_hidden(state->nearby, !status->enabled || !nearby);
}

static void _refresh(headset_page_t *state)
{
    const uint32_t generation = state->status.generation;
    const bt_headset_state_t mode = state->status.state;
    if (bt_headset_get_status(&state->status) != ESP_OK ||
            (generation && generation == state->status.generation))
    {
        return;
    }
    if (state->sheet && (!state->status.enabled || mode != state->status.state))
    {
        _dismiss(state);
    }
    _render(state);
}

static void _rescan(lv_event_t *event)
{
    headset_page_t *state = lv_event_get_user_data(event);
    _check(state, bt_headset_scan(true));
}

static void _changed(event_bus_msg_id_t id, uint32_t type, const void *data, size_t size, void *user_data)
{
    (void)id;
    (void)type;
    (void)data;
    (void)size;
    _refresh(user_data);
}

static void _timer(lv_timer_t *timer)
{
    _refresh(lv_timer_get_user_data(timer));
}

static void _mount(const app_manager_page_context_t *context)
{
    headset_page_t *state = context->state;
    state->status.generation = 0;
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    app_ui_page_create(&state->page, "蓝牙耳机", true);
    state->refresh = app_ui_page_set_action(&state->page, APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH,
                                            _rescan, state);
    state->notice = app_ui_add_body_label(state->page.content, "");
    state->saved_title = app_ui_add_section(state->page.content, "我的耳机");
    state->saved = app_ui_group_create(state->page.content);
    state->nearby_title = app_ui_add_section(state->page.content, "附近设备");
    state->nearby = app_ui_group_create(state->page.content);
    state->timer = app_ui_timer_create_passive(_timer, 1000, state);
    _refresh(state);
}

static void _resume(const app_manager_page_context_t *context)
{
    headset_page_t *state = context->state;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        event_bus_subscribe(BT_HEADSET_MSG, EVENT_BUS_SUB_TYPE_ANY, _changed, state,
                            EVENT_BUS_DISPATCH_UI, &state->subscription);
    }
    if (state->timer)
    {
        lv_timer_resume(state->timer);
    }
    _refresh(state);
    if (state->status.enabled && !state->status.scanning &&
            (state->status.state == BT_HEADSET_IDLE || state->status.state == BT_HEADSET_CONNECTED))
    {
        _check(state, bt_headset_scan(true));
    }
}

static esp_err_t _pause(const app_manager_page_context_t *context)
{
    headset_page_t *state = context->state;
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        esp_err_t result = event_bus_unsubscribe(state->subscription);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND)
        {
            return result;
        }
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    if (state->timer)
    {
        lv_timer_pause(state->timer);
    }
    _dismiss(state);
    (void)bt_headset_scan(false);
    return ESP_OK;
}

static void _unmount(const app_manager_page_context_t *context)
{
    headset_page_t *state = context->state;
    if (state->timer)
    {
        lv_timer_delete(state->timer);
    }
    app_ui_page_destroy(&state->page);
}

static const app_manager_page_ops_t s_headset_ops =
{
    .mount = _mount,
    .resume = _resume,
    .pause = _pause,
    .unmount = _unmount,
};

const app_manager_page_definition_t settings_headset_page_definition =
{
    .ops = &s_headset_ops,
    .memory_size = sizeof(headset_page_t),
};

#endif
