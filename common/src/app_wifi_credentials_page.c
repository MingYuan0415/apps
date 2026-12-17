#define DBG_TAG "app_wifi_credentials"
#include "mt_log.h"

#include "app_ui.h"
#include "app_ui_theme.h"
#include "app_wifi_credentials.h"
#include "app_wifi_settle.h"
#include "app_ui_ime.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CREDENTIALS_PASSWORD_HINT "8-63 位，或 64 位十六进制"

esp_err_t app_wifi_credentials_open(const char *app_id, const char *ssid, uint8_t security)
{
    app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = app_id,
        .page_id = APP_WIFI_CREDENTIALS_PAGE_ID,
    };
    if (ssid != NULL)
    {
        app_wifi_credentials_target_t target;
        if (!app_wifi_credentials_target_from_scan(ssid, security, &target))
        {
            return ESP_ERR_NOT_SUPPORTED;
        }
        request.has_arguments = true;
        request.arguments.version = APP_MANAGER_TYPED_BLOB_VERSION;
        request.arguments.type = APP_WIFI_CREDENTIALS_ARG_TYPE;
        request.arguments.size = sizeof(target);
        memcpy(request.arguments.payload, &target, sizeof(target));
    }
    return app_manager_navigate_async(&request, NULL, NULL);
}

typedef struct app_wifi_credentials_state
{
    app_ui_page_t page;
    app_ui_ime_t ime;
    lv_obj_t *ssid_input;
    lv_obj_t *password_row;
    lv_obj_t *password_input;
    lv_obj_t *reveal_button;
    lv_obj_t *reveal_label;
    lv_obj_t *open_chip;
    lv_obj_t *personal_chip;
    lv_obj_t *hint_label;
    lv_obj_t *error_label;
    lv_obj_t *connect_button;
    lv_timer_t *poll_timer;
    event_bus_sub_handle_t subscription;
    app_wifi_credentials_target_t target;
    app_wifi_credentials_flow_t flow;
    const app_manager_nav_request_t *success_request;
    connectivity_manager_operation_id_t cancel_operation;
    bool password_visible;
} app_wifi_credentials_state_t;

_Static_assert(sizeof(app_wifi_credentials_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Wi-Fi credentials page state exceeds the lifecycle arena slot");

static bool _credentials_is_open(const app_wifi_credentials_state_t *state)
{
    return state->target.security ==
           (uint8_t)CONNECTIVITY_MANAGER_SECURITY_OPEN;
}

static void _credentials_scrub_password(app_wifi_credentials_state_t *state)
{
    if (state->password_input != NULL)
    {
        lv_textarea_set_text(state->password_input, "");
        lv_textarea_set_password_mode(state->password_input, true);
    }
    state->password_visible = false;
    if (state->reveal_label != NULL)
    {
        lv_label_set_text(state->reveal_label, "显示");
    }
}

static esp_err_t _credentials_cancel_flow(app_wifi_credentials_state_t *state)
{
    if (state->flow.pending)
    {
        state->cancel_operation = state->flow.operation_id;
    }
    app_wifi_credentials_flow_clear(&state->flow);
    if (state->cancel_operation != 0U)
    {
        const esp_err_t result = connectivity_manager_cancel(state->cancel_operation);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND && result != ESP_ERR_INVALID_STATE)
        {
            return result;
        }
        state->cancel_operation = 0U;
    }
    return ESP_OK;
}

static void _credentials_render_security(
    app_wifi_credentials_state_t *state)
{
    const bool open = _credentials_is_open(state);
    if (state->open_chip != NULL)
    {
        app_ui_chip_set_selected(state->open_chip, open);
    }
    if (state->personal_chip != NULL)
    {
        app_ui_chip_set_selected(state->personal_chip, !open);
    }
    if (state->password_row != NULL)
    {
        lv_obj_set_hidden(state->password_row, open);
    }
    if (state->hint_label != NULL)
    {
        lv_label_set_text(state->hint_label,
                          open ? "开放网络，无需密码" :
                          CREDENTIALS_PASSWORD_HINT);
    }
    if (open)
    {
        _credentials_scrub_password(state);
    }
    /* Security changes resize the form (the password row can disappear or
     * reappear). Re-anchor at the top so the next frame does not inherit a
     * scroll offset from the previous form height. */
    if (state->page.content != NULL)
    {
        lv_obj_scroll_to_y(state->page.content, 0, LV_ANIM_OFF);
    }
}

/* Transient feedback is a root overlay; it must not participate in the page
 * flex flow or the keyboard would reflow the form on every message. */
static void _credentials_show_status(app_wifi_credentials_state_t *state,
                                     const char *text)
{
    if (state->page.root == NULL)
    {
        return;
    }
    (void)app_ui_toast_show(state->page.root, text);
}

static void _credentials_set_error(app_wifi_credentials_state_t *state,
                                   const char *text)
{
    if (state->error_label == NULL)
    {
        _credentials_show_status(state, text);
        return;
    }
    lv_label_set_text(state->error_label, text != NULL ? text : "");
    lv_obj_set_hidden(state->error_label, text == NULL || text[0] == '\0');
}

static void _credentials_clear_error(app_wifi_credentials_state_t *state)
{
    if (state->error_label != NULL)
    {
        lv_obj_set_hidden(state->error_label, true);
    }
}

static void _credentials_field_changed(lv_event_t *event)
{
    app_wifi_credentials_state_t *state = lv_event_get_user_data(event);
    if (state != NULL && lv_event_get_code(event) == LV_EVENT_VALUE_CHANGED)
    {
        _credentials_clear_error(state);
    }
}

static void _credentials_render_busy(app_wifi_credentials_state_t *state)
{
    if (state->connect_button == NULL)
    {
        return;
    }
    const bool canceling = state->cancel_operation != 0U;
    const bool busy = state->flow.pending || canceling;
    app_ui_button_set_text(state->connect_button, canceling ? "正在取消…" : busy ? "连接中…" : "连接");
    lv_obj_t *controls[] =
    {
        state->ssid_input, state->password_input, state->reveal_button,
        state->open_chip, state->personal_chip, state->connect_button,
    };
    for (size_t index = 0; index < sizeof(controls) / sizeof(controls[0]); ++index)
    {
        if (controls[index] == NULL)
        {
            continue;
        }
        lv_obj_set_clickable(controls[index], !busy);
        if (busy)
        {
            lv_obj_remove_state(controls[index], LV_STATE_FOCUSED);
            lv_obj_add_state(controls[index], LV_STATE_DISABLED);
        }
        else
        {
            lv_obj_remove_state(controls[index], LV_STATE_DISABLED);
        }
    }
}

static void _credentials_apply_target(
    app_wifi_credentials_state_t *state)
{
    if (state->ssid_input != NULL)
    {
        lv_textarea_set_text(state->ssid_input, state->target.ssid);
    }
    _credentials_render_security(state);
}

static void _credentials_submit(app_wifi_credentials_state_t *state)
{
    if (state->flow.pending || state->cancel_operation != 0U || state->ssid_input == NULL)
    {
        return;
    }
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID || state->poll_timer == NULL)
    {
        _credentials_set_error(state, "无法跟踪连接状态，请重新打开页面");
        return;
    }
    const bool personal = !_credentials_is_open(state);
    if (personal && state->password_input == NULL)
    {
        _credentials_show_status(state, "密码输入框不可用");
        return;
    }
    const char *ssid = lv_textarea_get_text(state->ssid_input);
    const char *password = personal ?
                           lv_textarea_get_text(state->password_input) : "";
    if (!app_wifi_credentials_validate(ssid, password, personal))
    {
        if (ssid == NULL || strlen(ssid) == 0U)
        {
            _credentials_set_error(state, "请输入网络名称");
        }
        else if (strlen(ssid) >
                 APP_WIFI_CREDENTIALS_SSID_MAX_BYTES)
        {
            _credentials_set_error(state, "网络名称最多 32 字节");
        }
        else
        {
            _credentials_set_error(state, "密码需为 8-63 位或 64 位十六进制");
        }
        return;
    }
    _credentials_clear_error(state);
    const connectivity_manager_credentials_t credentials =
    {
        .ssid = ssid,
        .ssid_length = strlen(ssid),
        .password = password,
        .password_length = strlen(password),
        .security = (connectivity_manager_security_t)state->target.security,
    };
    connectivity_manager_operation_id_t operation_id = 0U;
    const esp_err_t result = connectivity_manager_request_connect(
                                 &credentials, &operation_id);
    if (result != ESP_OK || operation_id == 0U)
    {
        _credentials_show_status(state, "当前无法发起连接");
        return;
    }
    app_wifi_credentials_flow_begin(&state->flow, operation_id,
                                    lv_tick_get());
    app_ui_ime_hide(&state->ime);
    if (state->password_visible)
    {
        state->password_visible = false;
        lv_textarea_set_password_mode(state->password_input, true);
        lv_label_set_text(state->reveal_label, "显示");
    }
    _credentials_render_busy(state);
}

static void _credentials_field_ready(lv_event_t *event)
{
    app_wifi_credentials_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_READY)
    {
        return;
    }
    if (lv_event_get_target(event) == state->ssid_input &&
            !_credentials_is_open(state))
    {
        app_ui_ime_show_for(&state->ime, state->password_input);
        return;
    }
    _credentials_submit(state);
}

static void _credentials_security_event(lv_event_t *event)
{
    app_wifi_credentials_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_CLICKED || state->flow.pending || state->cancel_operation != 0U)
    {
        return;
    }
    state->target.security =
        lv_event_get_target(event) == state->open_chip ?
        (uint8_t)CONNECTIVITY_MANAGER_SECURITY_OPEN :
        (uint8_t)CONNECTIVITY_MANAGER_SECURITY_PERSONAL;
    if (_credentials_is_open(state))
    {
        /* The password row is about to disappear; do not leave the English
         * keyboard bound to a hidden text area. */
        app_ui_ime_hide(&state->ime);
    }
    _credentials_render_security(state);
}

static void _credentials_reveal_event(lv_event_t *event)
{
    app_wifi_credentials_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) != LV_EVENT_CLICKED ||
            state->password_input == NULL)
    {
        return;
    }
    state->password_visible = !state->password_visible;
    lv_textarea_set_password_mode(state->password_input,
                                  !state->password_visible);
    if (state->reveal_label != NULL)
    {
        lv_label_set_text(state->reveal_label,
                          state->password_visible ? "隐藏" : "显示");
    }
}

static void _credentials_connect_event(lv_event_t *event)
{
    app_wifi_credentials_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        _credentials_submit(state);
    }
}

static void _credentials_flow_timeout(app_wifi_credentials_state_t *state)
{
    state->cancel_operation = state->flow.operation_id;
    (void)_credentials_cancel_flow(state);
    _credentials_render_busy(state);
    _credentials_show_status(state, "连接超时");
}

static void _credentials_settle(app_wifi_credentials_state_t *state,
                                const connectivity_manager_status_snapshot_t *status)
{
    if (!state->flow.pending)
    {
        return;
    }
    const app_wifi_credentials_status_view_t view =
    {
        .operation_id = status->operation_id,
        .operation_complete = status->operation_complete,
        .last_error_ok = status->last_error == ESP_OK && !status->operation_canceled &&
        status->state == CONNECTIVITY_MANAGER_STATE_IP_READY &&
        status->ipv4_address != 0U && app_wifi_link_warning(status, true) == NULL,
    };
    const app_wifi_credentials_flow_result_t result =
        app_wifi_credentials_flow_track(&state->flow, &view,
                                        lv_tick_get());
    switch (result)
    {
    case APP_WIFI_CREDENTIALS_FLOW_SUCCEEDED:
        _credentials_scrub_password(state);
        _credentials_render_busy(state);
        app_ui_ime_hide(&state->ime);
        _credentials_show_status(state, "已连接");
        if (state->success_request == NULL)
        {
            app_ui_request_back();
        }
        else if (app_manager_navigate_async(state->success_request, NULL, NULL) != ESP_OK)
        {
            _credentials_set_error(state, "已连接，请返回向导");
        }
        break;
    case APP_WIFI_CREDENTIALS_FLOW_FAILED:
    {
        _credentials_render_busy(state);
        const char *warning = app_wifi_link_warning(status, true);
        if (status->operation_canceled)
        {
            _credentials_show_status(state, "连接已取消");
        }
        else if (warning != NULL)
        {
            _credentials_scrub_password(state);
            app_ui_ime_hide(&state->ime);
            _credentials_set_error(state, warning);
        }
        else
        {
            const char *message = app_wifi_failure(status->failure);
            _credentials_set_error(state, message);
            _credentials_show_status(state, message);
        }
        if (status->failure == CONNECTIVITY_MANAGER_FAILURE_AUTHENTICATION &&
                state->password_input != NULL)
        {
            lv_obj_remove_state(state->password_input, LV_STATE_FOCUSED);
            app_ui_ime_show_for(&state->ime, state->password_input);
        }
        break;
    }
    case APP_WIFI_CREDENTIALS_FLOW_TIMEOUT:
        _credentials_flow_timeout(state);
        break;
    case APP_WIFI_CREDENTIALS_FLOW_WAIT:
    case APP_WIFI_CREDENTIALS_FLOW_NONE:
    default:
        break;
    }
}

static void _credentials_timer(lv_timer_t *timer)
{
    app_wifi_credentials_state_t *state = lv_timer_get_user_data(timer);
    if (state->cancel_operation != 0U)
    {
        if (_credentials_cancel_flow(state) == ESP_OK)
        {
            _credentials_render_busy(state);
        }
    }
    else if (state->flow.pending)
    {
        connectivity_manager_status_snapshot_t status = {0};
        (void)connectivity_manager_get_status(&status);
        _credentials_settle(state, &status);
    }
}

static void _credentials_event(event_bus_msg_id_t message_id, uint32_t subtype,
                               const void *payload, size_t size, void *user_data)
{
    app_wifi_credentials_state_t *state = user_data;
    if (message_id == CONNECTIVITY_MANAGER_MSG &&
            subtype == CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT &&
            payload && size == sizeof(connectivity_manager_status_snapshot_t))
    {
        const connectivity_manager_status_snapshot_t *status = payload;
        if (status->operation_complete && state->cancel_operation != 0U &&
                state->cancel_operation == status->operation_id)
        {
            state->cancel_operation = 0U;
            _credentials_render_busy(state);
        }
        else if (status->operation_complete && state->flow.operation_id == status->operation_id)
        {
            _credentials_settle(state, status);
        }
    }
}

static lv_obj_t *_credentials_add_label(lv_obj_t *parent, const char *text)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_font(label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *_credentials_add_form(lv_obj_t *parent)
{
    lv_obj_t *form = lv_obj_create(parent);
    lv_obj_remove_style_all(form);
    lv_obj_set_width(form, LV_PCT(100));
    lv_obj_set_height(form, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(form, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(form, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(form, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_pad_all(form, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(form, 4, 0);
    lv_obj_set_flex_flow(form, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(form, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    app_ui_make_passive(form, false);
    return form;
}

static lv_obj_t *_credentials_add_security_row(lv_obj_t *parent,
        app_wifi_credentials_state_t *state)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, APP_UI_CHIP_HEIGHT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, APP_UI_GAP, 0);
    app_ui_make_passive(row, false);

    lv_obj_t *label = _credentials_add_label(row, "安全类型");
    lv_obj_set_width(label, LV_SIZE_CONTENT);
    lv_obj_t *chips = app_ui_chip_row_create(row);
    lv_obj_set_width(chips, 0);
    lv_obj_set_flex_grow(chips, 1);
    lv_obj_set_height(chips, LV_PCT(100));
    state->open_chip = app_ui_chip_create(chips, "开放",
                                          _credentials_security_event, state);
    state->personal_chip = app_ui_chip_create(chips, "加密",
        _credentials_security_event, state);
    return row;
}

static void _credentials_back(lv_event_t *event)
{
    (void)event;
    app_ui_request_back();
}

static void _credentials_mount(const app_manager_page_context_t *context)
{
    app_wifi_credentials_state_t *state = context->state;
    state->page = (app_ui_page_t)
    {
        0
    };
    state->ssid_input = NULL;
    state->password_row = NULL;
    state->password_input = NULL;
    state->reveal_button = NULL;
    state->reveal_label = NULL;
    state->open_chip = NULL;
    state->personal_chip = NULL;
    state->hint_label = NULL;
    state->error_label = NULL;
    state->connect_button = NULL;
    state->poll_timer = NULL;
    state->password_visible = false;

    app_ui_page_create(&state->page, "连接网络", true);
    if (state->page.root == NULL)
    {
        return;
    }
    lv_obj_set_style_pad_row(state->page.content, APP_UI_GAP, 0);
    /* The credential form is the only content on this short page; keep its
     * bottom margin tight so the complete form and primary action fit without
     * an unnecessary scroll fold on the 368x448 target when the keyboard is
     * hidden. */
    lv_obj_set_style_pad_bottom(state->page.content, 0, 0);

    if (app_ui_ime_create(&state->page, &state->ime) != ESP_OK)
    {
        _credentials_show_status(state, "输入法不可用");
        return;
    }

    lv_obj_t *form = _credentials_add_form(state->page.content);
    _credentials_add_label(form, "网络名称");
    const app_ui_ime_textarea_config_t ssid_config =
    {
        .placeholder = "输入网络名称",
        .initial_text = state->target.ssid,
        .max_length = APP_WIFI_CREDENTIALS_SSID_MAX_BYTES,
        .max_bytes = APP_WIFI_CREDENTIALS_SSID_MAX_BYTES,
        .password = false,
        .allow_chinese = true,
        .default_language = APP_UI_IME_LANGUAGE_EN,
    };
    state->ssid_input = app_ui_ime_add_textarea(&state->ime, form,
        &ssid_config);
    if (state->ssid_input == NULL)
    {
        _credentials_show_status(state, "输入框创建失败");
        return;
    }
    lv_obj_add_event_cb(state->ssid_input, _credentials_field_ready,
                        LV_EVENT_READY, state);
    lv_obj_add_event_cb(state->ssid_input, _credentials_field_changed,
                        LV_EVENT_VALUE_CHANGED, state);

    (void)_credentials_add_security_row(form, state);

    state->password_row = lv_obj_create(form);
    lv_obj_remove_style_all(state->password_row);
    lv_obj_set_width(state->password_row, LV_PCT(100));
    lv_obj_set_height(state->password_row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(state->password_row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(state->password_row, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(state->password_row, false);
    _credentials_add_label(state->password_row, "密码");
    lv_obj_t *password_line = lv_obj_create(state->password_row);
    lv_obj_remove_style_all(password_line);
    lv_obj_set_width(password_line, LV_PCT(100));
    lv_obj_set_height(password_line, APP_UI_ROW_HEIGHT);
    lv_obj_set_flex_flow(password_line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(password_line, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(password_line, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(password_line, false);
    const app_ui_ime_textarea_config_t password_config =
    {
        .placeholder = "输入密码",
        .initial_text = NULL,
        .max_length = APP_WIFI_CREDENTIALS_PASSWORD_MAX_BYTES,
        .max_bytes = APP_WIFI_CREDENTIALS_PASSWORD_MAX_BYTES,
        .password = true,
        .allow_chinese = false,
        .default_language = APP_UI_IME_LANGUAGE_EN,
    };
    state->password_input = app_ui_ime_add_textarea(&state->ime, password_line,
        &password_config);
    if (state->password_input == NULL)
    {
        _credentials_show_status(state, "密码输入框创建失败");
    }
    else
    {
        lv_obj_set_width(state->password_input, 0);
        lv_obj_set_flex_grow(state->password_input, 1);
        lv_obj_add_event_cb(state->password_input, _credentials_field_ready,
                            LV_EVENT_READY, state);
        lv_obj_add_event_cb(state->password_input, _credentials_field_changed,
                            LV_EVENT_VALUE_CHANGED, state);
    }
    state->reveal_button = lv_button_create(password_line);
    lv_obj_set_width(state->reveal_button, 64);
    lv_obj_set_height(state->reveal_button, APP_UI_ROW_HEIGHT);
    lv_obj_set_style_radius(state->reveal_button, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_color(state->reveal_button,
                              lv_color_hex(APP_UI_COLOR_SURFACE_HI), 0);
    lv_obj_set_style_bg_opa(state->reveal_button, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(state->reveal_button, 0, 0);
    lv_obj_set_style_shadow_width(state->reveal_button, 0, 0);
    lv_obj_set_style_text_color(state->reveal_button,
                                lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(state->reveal_button,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    app_ui_click_only(state->reveal_button);
    lv_obj_add_event_cb(state->reveal_button, _credentials_reveal_event,
                        LV_EVENT_CLICKED, state);
    state->reveal_label = lv_label_create(state->reveal_button);
    lv_obj_set_style_text_font(state->reveal_label,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_label_set_text(state->reveal_label, "显示");
    lv_obj_center(state->reveal_label);

    state->hint_label = _credentials_add_label(form, CREDENTIALS_PASSWORD_HINT);
    lv_obj_set_width(state->hint_label, LV_PCT(100));
    state->error_label = _credentials_add_label(form, "");
    lv_obj_set_width(state->error_label, LV_PCT(100));
    lv_obj_set_style_text_color(state->error_label,
                                lv_color_hex(APP_UI_COLOR_WARNING), 0);
    lv_obj_set_hidden(state->error_label, true);

    lv_obj_t *button_row = app_ui_button_row_create(state->page.content,
        APP_UI_BUTTON_HEIGHT);
    if (state->success_request != NULL)
    {
        app_ui_button_create(button_row, "取消", _credentials_back, state);
    }
    state->connect_button = app_ui_button_create(button_row, "连接",
        _credentials_connect_event, state);
    app_ui_button_set_kind(state->connect_button, APP_UI_BUTTON_PRIMARY);
    state->poll_timer = app_ui_timer_create_passive(_credentials_timer, 500U,
        state);
    _credentials_apply_target(state);
    _credentials_render_busy(state);
}

static void _credentials_resume(const app_manager_page_context_t *context)
{
    app_wifi_credentials_state_t *state = context->state;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID &&
            event_bus_subscribe(CONNECTIVITY_MANAGER_MSG, CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT,
                                _credentials_event, state, EVENT_BUS_DISPATCH_UI, &state->subscription) != ESP_OK)
    {
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
        _credentials_set_error(state, "无法跟踪连接状态，请重新打开页面");
    }
    _credentials_render_security(state);
    _credentials_render_busy(state);
    if (state->poll_timer != NULL)
    {
        lv_timer_resume(state->poll_timer);
    }
    lv_obj_t *initial = state->target.ssid[0] == '\0' ? state->ssid_input :
                        (_credentials_is_open(state) ? NULL : state->password_input);
    if (initial != NULL)
    {
        app_ui_ime_show_for(&state->ime, initial);
    }
}

static esp_err_t _credentials_pause(const app_manager_page_context_t *context)
{
    app_wifi_credentials_state_t *state = context->state;
    if (state->flow.pending || state->cancel_operation != 0U)
    {
        const esp_err_t cancel = _credentials_cancel_flow(state);
        _credentials_render_busy(state);
        if (cancel != ESP_OK)
        {
            return cancel;
        }
    }
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        const esp_err_t result = event_bus_unsubscribe(state->subscription);
        if (result != ESP_OK && result != ESP_ERR_NOT_FOUND)
        {
            return result;
        }
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    app_ui_ime_pause(&state->ime);
    _credentials_scrub_password(state);
    return ESP_OK;
}

static void _credentials_unmount(const app_manager_page_context_t *context)
{
    app_wifi_credentials_state_t *state = context->state;
    (void)_credentials_cancel_flow(state);
    _credentials_scrub_password(state);
    if (state->poll_timer != NULL)
    {
        lv_timer_delete(state->poll_timer);
        state->poll_timer = NULL;
    }
    app_ui_ime_destroy(&state->ime);
    app_ui_page_destroy(&state->page);
    state->ssid_input = NULL;
    state->password_row = NULL;
    state->password_input = NULL;
    state->reveal_button = NULL;
    state->reveal_label = NULL;
    state->open_chip = NULL;
    state->personal_chip = NULL;
    state->hint_label = NULL;
    state->error_label = NULL;
    state->connect_button = NULL;
}

static void _credentials_start(const app_manager_page_context_t *context)
{
    app_wifi_credentials_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->success_request = context->route_user_data;
    state->target.security =
        (uint8_t)CONNECTIVITY_MANAGER_SECURITY_PERSONAL;
    if (context->arguments != NULL)
    {
        if (!app_wifi_credentials_target_decode(context->arguments,
                                                &state->target))
        {
            LOG_W("invalid Wi-Fi credential arguments");
            memset(&state->target, 0, sizeof(state->target));
            state->target.security =
                (uint8_t)CONNECTIVITY_MANAGER_SECURITY_PERSONAL;
        }
    }
}

static void _credentials_new_intent(
    const app_manager_page_context_t *context)
{
    app_wifi_credentials_state_t *state = context->state;
    app_wifi_credentials_target_t target;
    memset(&target, 0, sizeof(target));
    target.security = (uint8_t)CONNECTIVITY_MANAGER_SECURITY_PERSONAL;
    if (context->arguments != NULL)
    {
        if (!app_wifi_credentials_target_decode(context->arguments,
                                                &target))
        {
            memset(&target, 0, sizeof(target));
            target.security =
                (uint8_t)CONNECTIVITY_MANAGER_SECURITY_PERSONAL;
        }
    }

    /* A new target fully replaces the previous intent: cancel the old
     * connection, discard its password and close its keyboard before applying
     * the replacement. */
    const bool had_pending_flow = state->flow.pending;
    const esp_err_t cancel = _credentials_cancel_flow(state);
    _credentials_render_busy(state);
    app_ui_ime_hide(&state->ime);
    _credentials_scrub_password(state);
    _credentials_clear_error(state);
    if (had_pending_flow && cancel == ESP_OK)
    {
        _credentials_show_status(state, "已取消连接");
    }
    state->target = target;
    if (state->page.root != NULL)
    {
        _credentials_apply_target(state);
    }
}

static const app_manager_page_ops_t s_app_wifi_credentials_ops =
{
    .start = _credentials_start,
    .mount = _credentials_mount,
    .resume = _credentials_resume,
    .pause = _credentials_pause,
    .unmount = _credentials_unmount,
    .new_intent = _credentials_new_intent,
};

const app_manager_page_definition_t app_wifi_credentials_page_definition =
{
    .ops = &s_app_wifi_credentials_ops,
    .memory_size = sizeof(app_wifi_credentials_state_t),
};
