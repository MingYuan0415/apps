#define DBG_TAG "settings_factory_reset"
#include "mt_log.h"

#include "settings_factory_reset_page.h"

#include <string.h>

#include "app_ui.h"
#include "factory_reset_service.h"
#include "chore_service.h"

#include <stdbool.h>
#include <stdatomic.h>

typedef struct settings_factory_reset_state
{
    app_ui_page_t page;
    lv_obj_t *confirm_button;
    lv_obj_t *status_label;
    lv_obj_t *confirm_sheet;
    lv_timer_t *timer;
} settings_factory_reset_state_t;

_Static_assert(sizeof(settings_factory_reset_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Settings factory-reset state exceeds the lifecycle arena slot");

/* The confirmed request belongs to the device. A page may unmount while
 * the chore is queued, so the worker never retains a widget or page state. */
typedef enum reset_status
{
    RESET_IDLE,
    RESET_SAVING,
    RESET_SAVED,
    RESET_FAILED,
} reset_status_t;

static atomic_int s_status;
static bool s_committed;

static bool _reset_locked(void)
{
    const reset_status_t status = atomic_load(&s_status);
    return status == RESET_SAVING || status == RESET_SAVED;
}

static void _reset_render(settings_factory_reset_state_t *state);

static void _reset_poll(lv_timer_t *timer)
{
    if (atomic_load(&s_status) != RESET_SAVING)
    {
        _reset_render(lv_timer_get_user_data(timer));
    }
}

static bool _reset_monitor(settings_factory_reset_state_t *state)
{
    if (!state->timer)
    {
        state->timer = app_ui_timer_create_passive(_reset_poll, 100U, state);
    }
    if (state->timer)
    {
        lv_timer_resume(state->timer);
    }
    return state->timer != NULL;
}

static void _reset_render(settings_factory_reset_state_t *state)
{
    const reset_status_t status = atomic_load(&s_status);
    if (state->timer && status != RESET_SAVING)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    lv_obj_set_hidden(state->status_label, status == RESET_IDLE);
    if (status == RESET_IDLE)
    {
        return;
    }
    if (status == RESET_FAILED)
    {
        lv_obj_remove_state(state->confirm_button, LV_STATE_DISABLED);
        app_ui_set_status_text(state->status_label, "无法保存恢复请求，请重试", APP_UI_STATUS_ERROR);
        return;
    }
    lv_obj_add_state(state->confirm_button, LV_STATE_DISABLED);
    if (status == RESET_SAVING)
    {
        app_ui_set_status_text(state->status_label, _reset_monitor(state) ?
                               "正在保存恢复请求" : "请重新进入查看保存结果", APP_UI_STATUS_ACCENT);
    }
    else
    {
        app_ui_set_status_text(state->status_label, "已保存，下次启动时生效",
                               APP_UI_STATUS_SUCCESS);
    }
}

static void _settings_factory_reset_job(
    const chore_service_cancel_token_t *cancel, void *arg)
{
    (void)cancel;
    (void)arg;
    /* The factory-reset journal performs an NVS commit. Never run that on the
     * LVGL worker: its stack lives in PSRAM and a flash write asserts there. */
    const esp_err_t result = factory_reset_service_request();
    s_committed = result == ESP_OK;
    if (result != ESP_OK)
    {
        LOG_E("factory-reset request failed in worker: %s",
              esp_err_to_name(result));
    }
}

static void _reset_release(void *arg)
{
    (void)arg;
    /* Runs exactly once, including cancellation before the job starts. */
    atomic_store(&s_status, s_committed ? RESET_SAVED : RESET_FAILED);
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
    if (state == NULL || _reset_locked() || state->confirm_button == NULL)
    {
        return;
    }
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }

    s_committed = false;
    atomic_store(&s_status, RESET_SAVING);
    const chore_service_job_t job =
    {
        .run = _settings_factory_reset_job,
        .release = _reset_release,
    };
    chore_service_handle_t handle;
    const esp_err_t result = chore_service_submit(&job, &handle);
    if (result != ESP_OK)
    {
        atomic_store(&s_status, RESET_FAILED);
        LOG_E("factory-reset request failed: %s", esp_err_to_name(result));
    }
    _reset_render(state);
}

static void _settings_factory_reset_request(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    settings_factory_reset_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || _reset_locked() || state->confirm_sheet != NULL)
    {
        return;
    }
    state->confirm_sheet = app_ui_sheet_open(
                               state->page.root, "恢复出厂设置",
                               "重启后将清除设备绑定、网络和应用设置。照片和录音会保留。此操作无法撤销。");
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
                          "设备绑定授权\n蓝牙配对与通知订阅\nWi-Fi 配置\n本地传输状态和应用设置");

    lv_obj_t *warning = app_ui_add_body_label(state->page.content, "");
    char scratch[128];
    app_ui_set_prose_text(warning, "照片和录音会保留。",
                          scratch, sizeof(scratch));
    lv_obj_t *actions = app_ui_group_create(state->page.content);
    state->confirm_button = app_ui_group_add_danger(
                                actions, LV_SYMBOL_TRASH, "确认恢复出厂设置", NULL,
                                _settings_factory_reset_request, state);
    state->status_label = app_ui_add_body_label(state->page.content, "");
    _reset_render(state);
}

static esp_err_t _settings_factory_reset_pause(const app_manager_page_context_t *context)
{
    settings_factory_reset_state_t *state = context->state;
    if (state->timer)
    {
        lv_timer_pause(state->timer);
    }
    return ESP_OK;
}

static void _settings_factory_reset_resume(const app_manager_page_context_t *context)
{
    _reset_render(context->state);
}

static void _settings_factory_reset_unmount(
    const app_manager_page_context_t *context)
{
    settings_factory_reset_state_t *state = context->state;
    if (state->timer)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    if (state->confirm_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->confirm_sheet);
        state->confirm_sheet = NULL;
    }
    app_ui_page_destroy(&state->page);
    state->confirm_button = NULL;
    state->status_label = NULL;
}

static const app_manager_page_ops_t s_settings_factory_reset_ops =
{
    .mount = _settings_factory_reset_mount,
    .pause = _settings_factory_reset_pause,
    .resume = _settings_factory_reset_resume,
    .unmount = _settings_factory_reset_unmount,
};

const app_manager_page_definition_t settings_factory_reset_page_definition =
{
    .ops = &s_settings_factory_reset_ops,
    .memory_size = sizeof(settings_factory_reset_state_t),
};
