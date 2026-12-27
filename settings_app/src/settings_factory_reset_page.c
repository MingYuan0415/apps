#define DBG_TAG "settings_factory_reset"
#include "mt_log.h"

#include "settings_factory_reset_page.h"

#include <string.h>

#include "app_ui.h"
#include "factory_reset_service.h"
#include "chore_service.h"

#include <stdbool.h>

typedef struct settings_factory_reset_state
{
    app_ui_page_t page;
    lv_obj_t *confirm_button;
    lv_obj_t *status_label;
    lv_obj_t *confirm_sheet;
    bool accepted;
} settings_factory_reset_state_t;

_Static_assert(sizeof(settings_factory_reset_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Settings factory-reset state exceeds the lifecycle arena slot");

static void _settings_factory_reset_job(
    const chore_service_cancel_token_t *cancel, void *arg)
{
    (void)cancel;
    (void)arg;
    /* The factory-reset journal performs an NVS commit. Never run that on the
     * LVGL worker: its stack lives in PSRAM and a flash write asserts there. */
    const esp_err_t result = factory_reset_service_request();
    if (result != ESP_OK)
    {
        LOG_E("factory-reset request failed in worker: %s",
              esp_err_to_name(result));
    }
}

static void _settings_factory_reset_cancel(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_factory_reset_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }
}

static void _settings_factory_reset_confirm(lv_event_t *event)
{
    settings_factory_reset_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->accepted || state->confirm_button == NULL)
    {
        return;
    }
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }

    state->accepted = true;
    lv_obj_add_state(state->confirm_button, LV_STATE_DISABLED);
    lv_obj_set_hidden(state->status_label, false);
    app_ui_set_status_text(state->status_label, "正在保存恢复请求",
                           APP_UI_STATUS_ACCENT);

    const chore_service_job_t job =
    {
        .run = _settings_factory_reset_job,
    };
    chore_service_handle_t handle;
    const esp_err_t result = chore_service_submit(&job, &handle);
    if (result == ESP_OK)
    {
        app_ui_set_status_text(state->status_label,
                               "恢复请求已受理，正在重启",
                               APP_UI_STATUS_SUCCESS);
        return;
    }

    state->accepted = false;
    lv_obj_remove_state(state->confirm_button, LV_STATE_DISABLED);
    app_ui_set_status_text(state->status_label,
                           "无法保存恢复请求，请重试",
                           APP_UI_STATUS_ERROR);
    LOG_E("factory-reset request failed: %s", esp_err_to_name(result));
}

static void _settings_factory_reset_request(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_factory_reset_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->accepted || state->confirm_sheet != NULL)
    {
        return;
    }
    state->confirm_sheet = app_ui_sheet_open(
                               state->page.root, "恢复出厂设置",
                               "设备绑定、Wi-Fi 配置和本地数据将全部清除，随后设备会重新启动。此操作无法撤销。");
    if (state->confirm_sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->confirm_sheet, "恢复出厂设置", true,
                                  _settings_factory_reset_confirm, state);
    (void)app_ui_sheet_add_action(state->confirm_sheet, "取消", false,
                                  _settings_factory_reset_cancel, state);
}

static void _settings_factory_reset_mount(
    const app_manager_page_context_t *context)
{
    settings_factory_reset_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "恢复出厂设置", true);
    app_ui_add_section(state->page.content, "将清除的内容");
    app_ui_add_body_label(state->page.content,
                          "设备绑定授权\n蓝牙配对与 CCCD 状态\nWi-Fi 配置\n本地传输状态");

    lv_obj_t *warning = app_ui_add_body_label(state->page.content, "");
    char scratch[128];
    app_ui_set_prose_text(warning, "清除后设备会重新启动。此操作无法撤销。",
                          scratch, sizeof(scratch));
    lv_obj_t *actions = app_ui_group_create(state->page.content);
    state->confirm_button = app_ui_group_add_danger(
                                actions, LV_SYMBOL_TRASH, "确认恢复出厂设置", NULL,
                                _settings_factory_reset_request, state);
    state->status_label = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_hidden(state->status_label, true);
}

static void _settings_factory_reset_unmount(
    const app_manager_page_context_t *context)
{
    settings_factory_reset_state_t *state = context->state;
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }
    app_ui_page_destroy(&state->page);
    state->confirm_button = NULL;
    state->status_label = NULL;
    state->accepted = false;
}

static const app_manager_page_ops_t s_settings_factory_reset_ops =
{
    .mount = _settings_factory_reset_mount,
    .unmount = _settings_factory_reset_unmount,
};

const app_manager_page_definition_t settings_factory_reset_page_definition =
{
    .ops = &s_settings_factory_reset_ops,
    .memory_size = sizeof(settings_factory_reset_state_t),
};
