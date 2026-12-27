#include "music_app_internal.h"

#include "event_bus.h"

#include <string.h>

#define MUSIC_LOGIN_SETTLE_MS 33U
#define MUSIC_LOGIN_POLL_MS 500U
#define MUSIC_LOGIN_METHOD_ROW_HEIGHT 72
#define MUSIC_LOGIN_METHOD_ROW_PAD 8
#define MUSIC_LOGIN_METHOD_TEXT_MIN_HEIGHT \
    (MUSIC_LOGIN_METHOD_ROW_HEIGHT - 2 * MUSIC_LOGIN_METHOD_ROW_PAD)

typedef struct music_login_method_state
{
    app_ui_page_t page;
    lv_obj_t *status_label;
    lv_obj_t *subtitle_label;
    lv_obj_t *retry_button;
    lv_obj_t *qq_row;
    lv_obj_t *wechat_row;
    lv_timer_t *timer;
    event_bus_sub_handle_t subscription;
    uint32_t routed_ms;
    bool routed;
    bool history_checked;
} music_login_method_state_t;

_Static_assert(sizeof(music_login_method_state_t) <=
               APP_MANAGER_PAGE_STATE_BYTES,
               "Music login method state exceeds the page arena");

static void _method_update(music_login_method_state_t *state);

static void _method_channel_clicked(lv_event_t *event)
{
    if (music_ui_session_cleanup_busy())
    {
        return;
    }
    const uintptr_t encoded = (uintptr_t)lv_obj_get_user_data(
                                  lv_event_get_target_obj(event));
    const music_login_type_t type = encoded == MUSIC_LOGIN_TYPE_WECHAT ?
                                    MUSIC_LOGIN_TYPE_WECHAT :
                                    MUSIC_LOGIN_TYPE_QQ;
    (void)music_ui_open_login_qr(type);
}

static void _method_retry_clicked(lv_event_t *event)
{
    music_login_method_state_t *state = lv_event_get_user_data(event);
    if (state != NULL)
    {
        (void)music_service_retry();
        _method_update(state);
    }
}

static lv_obj_t *_method_channel_row(lv_obj_t *parent,
                                     const char *title, const char *subtitle,
                                     music_login_type_t type)
{
    lv_obj_t *row = lv_button_create(parent);
    if (row == NULL)
    {
        return NULL;
    }
    app_ui_click_only(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(row, MUSIC_LOGIN_METHOD_ROW_HEIGHT, 0);
    music_ui_flat_button_reset(row, APP_UI_RADIUS_CARD);
    lv_obj_set_style_bg_color(row, lv_color_hex(MUSIC_COLOR_PANEL), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(MUSIC_COLOR_PRESSED),
                              LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(row, MUSIC_LOGIN_METHOD_ROW_PAD, 0);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_user_data(row, (void *)(uintptr_t)type);
    lv_obj_set_style_pad_hor(row, APP_UI_CARD_PAD, 0);
    lv_obj_t *text = lv_obj_create(row);
    if (text == NULL)
    {
        return row;
    }
    lv_obj_remove_style_all(text);
    lv_obj_set_width(text, 0);
    lv_obj_set_flex_grow(text, 1);
    lv_obj_set_height(text, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(text, MUSIC_LOGIN_METHOD_TEXT_MIN_HEIGHT, 0);
    lv_obj_set_flex_flow(text, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(text, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(text, 2, 0);
    app_ui_make_passive(text, false);
    (void)music_ui_row_label(text, title, APP_THEME_FONT_BODY,
                             MUSIC_COLOR_INK, LV_PCT(100));
    (void)music_ui_row_label(text, subtitle, APP_THEME_FONT_SMALL,
                             MUSIC_COLOR_MUTED, LV_PCT(100));
    lv_obj_t *chevron = music_ui_image(row, APP_IMAGE_UI_CHEVRON_RIGHT,
                                       LV_SYMBOL_RIGHT, 20);
    if (chevron != NULL)
    {
        app_ui_icon_set_color(chevron, MUSIC_COLOR_MINT);
    }
    lv_obj_add_event_cb(row, _method_channel_clicked, LV_EVENT_CLICKED, NULL);
    return row;
}

static void _method_set_enabled(music_login_method_state_t *state, bool enabled)
{
    lv_obj_t *rows[] = {state->qq_row, state->wechat_row};
    for (size_t index = 0U; index < sizeof(rows) / sizeof(rows[0]); ++index)
    {
        if (rows[index] == NULL)
        {
            continue;
        }
        if (enabled)
        {
            lv_obj_remove_state(rows[index], LV_STATE_DISABLED);
        }
        else
        {
            lv_obj_add_state(rows[index], LV_STATE_DISABLED);
        }
    }
}

static void _method_set_retry(music_login_method_state_t *state, bool visible)
{
    if (state->retry_button != NULL)
    {
        lv_obj_set_hidden(state->retry_button, !visible);
    }
    if (state->subtitle_label != NULL)
    {
        lv_obj_set_hidden(state->subtitle_label, visible);
    }
}

static void _method_update(music_login_method_state_t *state)
{
    music_service_status_t status;
    if (music_service_get_status(&status) != ESP_OK)
    {
        app_ui_set_status_text(state->status_label, "音乐服务暂不可用",
                               APP_UI_STATUS_WARNING);
        lv_obj_set_hidden(state->status_label, false);
        _method_set_retry(state, true);
        _method_set_enabled(state, false);
        return;
    }
    if (state->routed &&
            (uint32_t)(lv_tick_get() - state->routed_ms) >= 2000U &&
            app_page_is_actived(APP_MANAGER_ID_MUSIC, MUSIC_PAGE_LOGIN_METHOD))
    {
        state->routed = false;
    }

    if (status.state == MUSIC_SERVICE_STATE_READY && status.logged_in)
    {
        if (!state->routed)
        {
            state->routed = true;
            state->routed_ms = lv_tick_get();
            (void)music_ui_open_player();
        }
        return;
    }

    /* A direct entry can reach this page with a previous account's player
     * still in the background. The page stack becomes queryable after resume. */
    if (!state->history_checked &&
            (status.state == MUSIC_SERVICE_STATE_LOGGED_OUT ||
             music_ui_login_required(&status) || music_ui_storage_failure(&status)) &&
            app_page_is_actived(APP_MANAGER_ID_MUSIC, MUSIC_PAGE_LOGIN_METHOD))
    {
        state->history_checked = true;
        if (!music_ui_session_cleanup_busy())
        {
            (void)music_ui_reset_to_login();
        }
    }

    const bool service_error =
        status.state == MUSIC_SERVICE_STATE_ERROR;
    const bool waiting = !status.network_ready || !status.time_ready;
    const bool retry = service_error ||
                       (status.failure != MUSIC_SERVICE_FAILURE_NONE &&
                        status.state != MUSIC_SERVICE_STATE_AUTH_REQUIRED &&
                        status.state !=
                        MUSIC_SERVICE_STATE_VALIDATING_SESSION);
    _method_set_retry(state, retry);
    if (retry)
    {
        app_ui_set_status_text(
            state->status_label,
            status.failure != MUSIC_SERVICE_FAILURE_NONE ?
            music_ui_failure_text(status.failure) : "音乐服务暂不可用",
            APP_UI_STATUS_WARNING);
        lv_obj_set_hidden(state->status_label, false);
    }
    else if (!status.network_ready)
    {
        app_ui_set_status_text(state->status_label, "等待网络连接",
                               APP_UI_STATUS_NEUTRAL);
        lv_obj_set_hidden(state->status_label, false);
    }
    else if (!status.time_ready)
    {
        app_ui_set_status_text(state->status_label, "等待时间同步",
                               APP_UI_STATUS_NEUTRAL);
        lv_obj_set_hidden(state->status_label, false);
    }
    else if (music_ui_login_required(&status))
    {
        app_ui_set_status_text(state->status_label, "登录已过期，请重新登录",
                               APP_UI_STATUS_WARNING);
        lv_obj_set_hidden(state->status_label, false);
    }
    else if (music_ui_storage_failure(&status))
    {
        app_ui_set_status_text(state->status_label,
                               "登录态保存失败，请重新登录",
                               APP_UI_STATUS_WARNING);
        lv_obj_set_hidden(state->status_label, false);
    }
    else if (music_ui_validation_pending(&status))
    {
        app_ui_set_status_text(state->status_label, "正在验证登录状态…",
                               APP_UI_STATUS_NEUTRAL);
        lv_obj_set_hidden(state->status_label, false);
    }
    else
    {
        lv_obj_set_hidden(state->status_label, true);
    }
    _method_set_enabled(state,
                        !waiting && !retry &&
                        !music_ui_session_cleanup_busy() &&
                        !music_ui_validation_pending(&status));
}

static void _method_timer_cb(lv_timer_t *timer)
{
    /* Check the committed stack before the first Back or sign-in tap. */
    if (app_manager_is_transitioning())
    {
        return;
    }
    _method_update(lv_timer_get_user_data(timer));
    lv_timer_set_period(timer, music_ui_session_cleanup_busy() ? MUSIC_LOGIN_SETTLE_MS : MUSIC_LOGIN_POLL_MS);
}

static void _method_event_cb(event_bus_msg_id_t msg_id, uint32_t sub_type,
                             const void *payload, size_t payload_size,
                             void *user_data)
{
    (void)msg_id;
    (void)sub_type;
    (void)payload;
    (void)payload_size;
    music_login_method_state_t *state = user_data;
    if (state != NULL)
    {
        _method_update(state);
    }
}

static void _method_mount(const app_manager_page_context_t *context)
{
    music_login_method_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    app_ui_page_create(&state->page, "QQ 音乐", true);
    app_ui_page_set_palette(&state->page, &music_palette);
    lv_obj_set_style_pad_ver(state->page.header, APP_UI_CARD_PAD, 0);
    app_ui_page_set_subtitle(&state->page, "登录后同步歌单与收藏");
    state->subtitle_label = state->page.subtitle;
    state->status_label = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_style_text_font(state->status_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_hidden(state->status_label, true);
    state->retry_button = music_ui_retry_button(state->page.header, _method_retry_clicked, state);
    if (state->retry_button != NULL)
    {
        lv_obj_set_hidden(state->retry_button, true);
    }
    state->qq_row = _method_channel_row(state->page.content,
                                        "QQ 扫码登录",
                                        "使用手机 QQ 扫一扫",
                                        MUSIC_LOGIN_TYPE_QQ);
    state->wechat_row = _method_channel_row(state->page.content,
                                            "微信扫码登录",
                                            "使用微信扫一扫",
                                            MUSIC_LOGIN_TYPE_WECHAT);
}

static void _method_resume(const app_manager_page_context_t *context)
{
    music_login_method_state_t *state = context->state;
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    (void)event_bus_subscribe(MUSIC_SERVICE_MSG, EVENT_BUS_SUB_TYPE_ANY,
                              _method_event_cb, state,
                              EVENT_BUS_DISPATCH_UI, &state->subscription);
    state->timer = lv_timer_create(_method_timer_cb, MUSIC_LOGIN_SETTLE_MS, state);
    state->history_checked = false;
    _method_update(state);
}

static esp_err_t _method_pause(const app_manager_page_context_t *context)
{
    music_login_method_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        (void)event_bus_unsubscribe(state->subscription);
        state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    }
    return ESP_OK;
}

static void _method_unmount(const app_manager_page_context_t *context)
{
    music_login_method_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
}

static const app_manager_page_ops_t s_login_method_ops =
{
    .mount = _method_mount,
    .resume = _method_resume,
    .pause = _method_pause,
    .unmount = _method_unmount,
};

const app_manager_page_definition_t music_login_method_page_definition =
{
    .ops = &s_login_method_ops,
    .memory_size = sizeof(music_login_method_state_t),
};
