#include "setup_flow.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "app_wifi_settle.h"
#include "chore_service.h"
#include "onboarding_service.h"
#include "setup_wifi_adapter.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

typedef enum
{
    SETUP_CHOOSE,
    SETUP_CONNECTED,
    SETUP_SAVING,
    SETUP_SAVE_FAILED,
    SETUP_LEAVING,
    SETUP_LEAVE_FAILED,
} setup_stage_t;

typedef struct setup_root
{
    app_ui_page_t page;
    lv_obj_t *wifi;
    lv_obj_t *check;
    lv_obj_t *heading;
    lv_obj_t *detail;
    lv_obj_t *primary;
    lv_obj_t *secondary;
    lv_obj_t *later;
    lv_obj_t *back;
    lv_timer_t *timer;
    setup_wifi_adapter_t adapter;
    setup_stage_t stage;
    bool first_run;
    bool complete;
    bool changing;
    const char *primary_page;
    connectivity_manager_operation_id_t accepted_connection;
    connectivity_manager_operation_id_t link_operation;
    char network[CONNECTIVITY_MANAGER_SSID_MAX_BYTES + 1U];
} setup_root_t;

_Static_assert(sizeof(setup_root_t) <= APP_MANAGER_PAGE_STATE_BYTES, "Setup root exceeds slot");

static atomic_int s_save_result;
static atomic_int s_leave_result;

static void _setup_save_job(const chore_service_cancel_token_t *cancel, void *arg)
{
    (void)cancel;
    const esp_err_t result = (uintptr_t)arg ? onboarding_service_complete() : onboarding_service_defer();
    atomic_store(&s_save_result, result);
}

static void _setup_left(esp_err_t result, void *context)
{
    (void)context;
    atomic_store(&s_leave_result, result);
}

static void _setup_leave(setup_root_t *state)
{
    const app_manager_nav_request_t request =
    {
        .operation = state->first_run ? APP_MANAGER_NAV_OP_FINISH_EXCLUSIVE : APP_MANAGER_NAV_OP_BACK,
        .app_id = state->first_run ? APP_MANAGER_ID_HOME : APP_MANAGER_ID_SETUP,
    };
    state->stage = SETUP_LEAVING;
    atomic_store(&s_leave_result, ESP_ERR_NOT_FINISHED);
    if (app_manager_navigate_async(&request, _setup_left, NULL) != ESP_OK)
    {
        state->stage = SETUP_LEAVE_FAILED;
    }
}

static void _setup_present(setup_root_t *state, const char *title, const char *detail,
                           const char *primary, const char *secondary, bool later)
{
    const bool connected = state->stage == SETUP_CONNECTED;
    lv_obj_set_hidden(state->wifi, connected);
    lv_obj_set_hidden(state->check, !connected);
    app_ui_label_set_text_if(state->heading, title);
    app_ui_label_set_text_if(state->detail, detail);
    lv_obj_set_hidden(lv_obj_get_parent(state->primary), primary == NULL);
    lv_obj_set_hidden(lv_obj_get_parent(state->secondary), secondary == NULL);
    lv_obj_set_hidden(lv_obj_get_parent(state->later), !later || (!state->first_run && !state->changing));
    if (state->back != NULL)
    {
        lv_obj_set_hidden(state->back, state->stage == SETUP_SAVING || state->stage == SETUP_LEAVING);
    }
    if (primary != NULL)
    {
        app_ui_button_set_text(state->primary, primary);
    }
    if (secondary != NULL)
    {
        app_ui_button_set_text(state->secondary, secondary);
    }
}

static void _setup_refresh(setup_root_t *state)
{
    if (state->stage == SETUP_SAVING)
    {
        const esp_err_t result = atomic_load(&s_save_result);
        if (result == ESP_ERR_NOT_FINISHED)
        {
            _setup_present(state, "正在保存", "", NULL, NULL, false);
            return;
        }
        if (result == ESP_OK)
        {
            _setup_leave(state);
        }
        else
        {
            state->stage = SETUP_SAVE_FAILED;
        }
    }
    if (state->stage == SETUP_LEAVING)
    {
        const esp_err_t result = atomic_load(&s_leave_result);
        if (result == ESP_ERR_NOT_FINISHED || result == ESP_OK)
        {
            return;
        }
        state->stage = SETUP_LEAVE_FAILED;
    }
    if (state->stage == SETUP_LEAVE_FAILED)
    {
        _setup_present(state, "页面打开失败", "请重试", "重试", NULL, false);
        return;
    }
    if (state->stage == SETUP_SAVE_FAILED)
    {
        _setup_present(state, "引导记录未保存", state->first_run ? "下次开机将再次引导" : "请重试",
                       "重试保存", state->first_run ? "仅本次进入主页" : NULL, false);
        return;
    }

    connectivity_manager_status_snapshot_t status = {0};
    const bool available = connectivity_manager_get_status(&status) == ESP_OK && status.available;
    const bool offline = status.state == CONNECTIVITY_MANAGER_STATE_OFFLINE;
    const bool connected = setup_flow_connected(&status);
    const bool fallback = status.link_operation_id != state->accepted_connection && setup_flow_fallback(&status);
    if (!connected || status.link_operation_id != state->link_operation ||
            strcmp(status.connected_ssid, state->network) != 0)
    {
        state->changing = connected && fallback;
        state->link_operation = connected ? status.link_operation_id : 0U;
        memcpy(state->network, status.connected_ssid, sizeof(state->network));
    }
    if (!state->changing && connected)
    {
        state->stage = SETUP_CONNECTED;
        _setup_present(state, "Wi-Fi 已连接", state->network,
                       state->first_run ? "进入主页" : "完成并返回设置", "更换网络", false);
        return;
    }
    state->stage = SETUP_CHOOSE;
    const char *warning = app_wifi_link_warning(&status, true);
    const char *detail = warning != NULL ? warning : "联网后同步时间和天气";
    if (warning == NULL && status.state == CONNECTIVITY_MANAGER_STATE_IP_READY && status.ipv4_address != 0U &&
            strcmp(status.ssid, status.connected_ssid) != 0)
    {
        detail = "尚未连接所选网络";
    }
    if (status.state == CONNECTIVITY_MANAGER_STATE_CONNECTING ||
            status.state == CONNECTIVITY_MANAGER_STATE_WAITING_IP)
    {
        detail = app_wifi_summary(&status);
    }
    char current[sizeof(state->network) + sizeof("当前：")];
    if (state->changing)
    {
        snprintf(current, sizeof(current), "当前：%s", state->network);
        detail = current;
    }
    app_ui_button_set_text(state->later, state->changing ? "使用当前网络" :
                           "稍后设置");
    const char *title = state->first_run ? "欢迎使用 MicroTech" : "连接向导";
    if (state->changing)
    {
        title = fallback ? "未连上目标网络" : "更换网络";
    }
    state->primary_page = !available ? NULL : offline ? SETUP_WIFI : SETUP_PHONE;
    _setup_present(state, title, !available ? "Wi-Fi 服务不可用，请重启设备" :
                   offline ? "Wi-Fi 启动失败，请重新扫描" : detail,
                   !available ? NULL : offline ? "重新扫描" : "手机配网",
                   available && !offline ? "在设备上配网" : NULL, true);
}

static void _setup_save(setup_root_t *state, bool complete)
{
    if (complete)
    {
        connectivity_manager_status_snapshot_t status;
        if (connectivity_manager_get_status(&status) != ESP_OK || !setup_flow_connected(&status) ||
                status.link_operation_id != state->link_operation || strcmp(status.connected_ssid, state->network) != 0)
        {
            state->stage = SETUP_CHOOSE;
            app_ui_toast_show(state->page.root, "网络已变化，请重新确认");
            return;
        }
    }
    const onboarding_service_state_t target = complete ? ONBOARDING_SERVICE_COMPLETED :
        ONBOARDING_SERVICE_DEFERRED;
    onboarding_service_state_t current;
    if (onboarding_service_get_state(&current) == ESP_OK && current >= target)
    {
        _setup_leave(state);
        return;
    }
    state->complete = complete;
    if (state->timer == NULL || atomic_load(&s_save_result) == ESP_ERR_NOT_FINISHED)
    {
        state->stage = SETUP_SAVE_FAILED;
        return;
    }
    const chore_service_job_t job = {.run = _setup_save_job, .arg = (void *)(uintptr_t)complete};
    chore_service_handle_t handle;
    state->stage = SETUP_SAVING;
    lv_timer_set_period(state->timer, 150U);
    atomic_store(&s_save_result, ESP_ERR_NOT_FINISHED);
    const esp_err_t result = chore_service_submit(&job, &handle);
    if (result != ESP_OK)
    {
        atomic_store(&s_save_result, result);
        state->stage = SETUP_SAVE_FAILED;
    }
}

static void _setup_action(lv_event_t *event)
{
    setup_root_t *state = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target(event);
    const bool primary = button == state->primary;
    switch (state->stage)
    {
    case SETUP_CHOOSE:
        if (button == state->later)
        {
            if (state->changing)
            {
                state->accepted_connection = state->link_operation;
                state->changing = false;
            }
            else if (state->first_run)
            {
                _setup_save(state, false);
            }
            else
            {
                _setup_leave(state);
            }
        }
        else if (state->primary_page != NULL && setup_flow_open(primary ? state->primary_page : SETUP_WIFI) != ESP_OK)
        {
            app_ui_toast_show(state->page.root, "无法打开配网页面，请重试");
        }
        break;
    case SETUP_CONNECTED:
        if (primary)
        {
            _setup_save(state, true);
        }
        else
        {
            state->changing = true;
        }
        break;
    case SETUP_SAVE_FAILED:
        if (primary)
        {
            _setup_save(state, state->complete);
        }
        else
        {
            _setup_leave(state);
        }
        break;
    case SETUP_LEAVE_FAILED:
        _setup_leave(state);
        break;
    default:
        return;
    }
    _setup_refresh(state);
}

static void _setup_timer(lv_timer_t *timer)
{
    _setup_refresh(lv_timer_get_user_data(timer));
}

static void _setup_network(const connectivity_manager_status_snapshot_t *status,
                           setup_wifi_status_scope_t scope, void *user_data)
{
    (void)status;
    (void)scope;
    _setup_refresh(user_data);
}

static lv_obj_t *_setup_button(setup_root_t *state, const char *text, int32_t height)
{
    lv_obj_t *row = app_ui_button_row_create(state->page.content, height);
    return app_ui_button_create(row, text, _setup_action, state);
}

static void _setup_start(const app_manager_page_context_t *context)
{
    setup_root_t *state = context->state;
    state->first_run = context->exclusive;
    connectivity_manager_status_snapshot_t status;
    if (connectivity_manager_get_status(&status) == ESP_OK)
    {
        state->accepted_connection = status.link_operation_id;
    }
}

static void _setup_back(lv_event_t *event)
{
    _setup_leave(lv_event_get_user_data(event));
}

static void _setup_mount(const app_manager_page_context_t *context)
{
    setup_root_t *state = context->state;
    app_ui_page_create_home(&state->page);
    lv_obj_t *content = state->page.content;
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    state->back = NULL;
    if (!state->first_run)
    {
        state->back = app_ui_icon_button_create(content, APP_IMAGE_UI_BACK, LV_SYMBOL_LEFT,
                                                APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _setup_back, state);
        lv_obj_set_ignore_layout(state->back, true);
        lv_obj_align(state->back, LV_ALIGN_TOP_LEFT, 0, APP_UI_GAP_TIGHT - APP_UI_BUTTON_HEIGHT);
        lv_obj_set_style_pad_top(content, APP_UI_BUTTON_HEIGHT, 0);
    }
    lv_obj_t *intro = lv_obj_create(content);
    lv_obj_remove_style_all(intro);
    lv_obj_set_size(intro, LV_PCT(100), 0);
    lv_obj_set_flex_grow(intro, 1);
    lv_obj_set_flex_flow(intro, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(intro, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(intro, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(intro, false);
    state->wifi = app_ui_image(intro, APP_IMAGE_SETUP_ICON, LV_SYMBOL_WIFI, 72);
    state->check = app_ui_image(intro, APP_IMAGE_UI_CHECK, LV_SYMBOL_OK, 64);
    app_ui_icon_set_color(state->check, APP_UI_COLOR_SUCCESS);
    state->heading = app_ui_add_body_label(intro, "");
    lv_obj_set_style_text_font(state->heading, app_ui_font(APP_THEME_FONT_HEAD), 0);
    lv_obj_set_style_text_align(state->heading, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(state->heading, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    state->detail = app_ui_add_body_label(intro, "");
    lv_obj_set_style_text_align(state->detail, LV_TEXT_ALIGN_CENTER, 0);
    state->primary = _setup_button(state, "", APP_UI_BUTTON_HEIGHT);
    app_ui_button_set_kind(state->primary, APP_UI_BUTTON_PRIMARY);
    state->secondary = _setup_button(state, "", APP_UI_BUTTON_HEIGHT);
    state->later = _setup_button(state, "", APP_UI_CHIP_HEIGHT);
    lv_obj_set_style_bg_opa(state->later, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(state->later, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    state->timer = app_ui_timer_create_passive(_setup_timer, 1000U, state);
}

static void _setup_resume(const app_manager_page_context_t *context)
{
    setup_root_t *state = context->state;
    state->changing = false;
    state->link_operation = 0U;
    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
    }
    if (setup_wifi_adapter_open(&state->adapter, _setup_network, state) != ESP_OK)
    {
        _setup_refresh(state);
    }
}

static esp_err_t _setup_pause(const app_manager_page_context_t *context)
{
    setup_root_t *state = context->state;
    const esp_err_t result = setup_wifi_adapter_close(&state->adapter);
    if (result == ESP_OK && state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    return result;
}

static void _setup_unmount(const app_manager_page_context_t *context)
{
    setup_root_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    app_ui_page_destroy(&state->page);
}

static const app_manager_page_ops_t s_setup_ops =
{
    .start = _setup_start, .mount = _setup_mount, .resume = _setup_resume,
    .pause = _setup_pause, .unmount = _setup_unmount,
};

const app_manager_page_definition_t setup_root_definition =
{
    .ops = &s_setup_ops, .memory_size = sizeof(setup_root_t),
};
