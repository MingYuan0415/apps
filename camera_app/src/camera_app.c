#define DBG_TAG "camera_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_manager_ids.h"
#include "app_theme.h"
#include "app_theme_colors.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "camera_service.h"

#include <string.h>

#define CAMERA_TIMER_PERIOD_MS 33U
#define CAMERA_STATUS_STARTING "正在启动相机"
#define CAMERA_STATUS_MISSING "未检测到摄像头"
#define CAMERA_MISSING_HINT "关机检查排线后再开机"
#define CAMERA_STATUS_START_FAILED "相机启动失败"
#define CAMERA_STATUS_INTERRUPTED "预览中断"

typedef struct camera_page_state
{
    lv_obj_t *root;
    lv_obj_t *preview_image;
    lv_obj_t *status_label;
    lv_obj_t *hint_label;
    lv_obj_t *retry_row;
    lv_timer_t *timer;
    lv_image_dsc_t descriptor;
    camera_preview_t view;
    uint32_t session;
    bool image_bound;
} camera_page_state_t;

_Static_assert(sizeof(camera_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Camera page state exceeds lifecycle arena slot");

static void _camera_set_status(camera_page_state_t *state, const char *text,
                               bool can_retry)
{
    lv_obj_set_hidden(state->preview_image, true);
    lv_obj_set_hidden(state->status_label, false);
    lv_label_set_text(state->status_label, text);
    lv_obj_align(state->status_label, LV_ALIGN_CENTER, 0, can_retry ? -24 : 0);
    lv_obj_set_hidden(state->hint_label, true);
    lv_obj_set_hidden(state->retry_row, !can_retry);
}

static void _camera_show_missing(camera_page_state_t *state)
{
    _camera_set_status(state, CAMERA_STATUS_MISSING, false);
    lv_obj_set_hidden(state->hint_label, false);
}

static void _camera_show_preview(camera_page_state_t *state)
{
    lv_obj_set_hidden(state->status_label, true);
    lv_obj_set_hidden(state->hint_label, true);
    lv_obj_set_hidden(state->retry_row, true);
    lv_obj_set_hidden(state->preview_image, false);
}

static void _camera_unbind_image(camera_page_state_t *state)
{
    if (state->image_bound && state->preview_image != NULL)
    {
        lv_image_set_src(state->preview_image, NULL);
    }
    if (state->image_bound)
    {
        lv_image_cache_drop(&state->descriptor);
    }
    state->image_bound = false;
    memset(&state->descriptor, 0, sizeof(state->descriptor));
}

static esp_err_t _camera_release_view(camera_page_state_t *state)
{
    _camera_unbind_image(state);
    if (state->view.pixels != NULL)
    {
        esp_err_t err = camera_service_release_preview(state->session,
            &state->view);
        if (err != ESP_OK)
        {
            LOG_W("release preview fail: %s", esp_err_to_name(err));
            return err;
        }
    }
    return ESP_OK;
}

static void _camera_bind_view(camera_page_state_t *state)
{
    if (state->view.pixels == NULL || state->preview_image == NULL)
    {
        return;
    }
    state->descriptor = (lv_image_dsc_t)
    {
        .header =
        {
            .magic = LV_IMAGE_HEADER_MAGIC,
            .cf = LV_COLOR_FORMAT_RGB565,
            .w = CAMERA_PREVIEW_WIDTH,
            .h = CAMERA_PREVIEW_HEIGHT,
            .stride = CAMERA_PREVIEW_WIDTH * sizeof(uint16_t),
        },
        .data_size = CAMERA_PREVIEW_WIDTH * CAMERA_PREVIEW_HEIGHT * sizeof(uint16_t),
        .data = (const uint8_t *)state->view.pixels,
    };
    if (!state->image_bound)
    {
        _camera_show_preview(state);
    }
    state->image_bound = true;
    lv_image_set_src(state->preview_image, &state->descriptor);
    lv_obj_invalidate(state->preview_image);
}

static esp_err_t _camera_release_session(camera_page_state_t *state)
{
    esp_err_t err = _camera_release_view(state);
    if (err != ESP_OK)
    {
        return err;
    }
    if (state->session != 0U)
    {
        err = camera_service_stop(state->session);
        if (err != ESP_OK)
        {
            LOG_W("camera stop fail: %s", esp_err_to_name(err));
            return err;
        }
        state->session = 0U;
    }
    return ESP_OK;
}

static void _camera_stream_failed(camera_page_state_t *state)
{
    bool had_frame = state->image_bound;
    lv_timer_pause(state->timer);
    (void)_camera_release_view(state);
    _camera_set_status(state, had_frame ? CAMERA_STATUS_INTERRUPTED
                       : CAMERA_STATUS_START_FAILED, true);
}

static void _camera_tick(lv_timer_t *timer)
{
    camera_page_state_t *state = lv_timer_get_user_data(timer);
    if (state == NULL || state->session == 0U)
    {
        return;
    }

    camera_service_status_t status = {0};
    esp_err_t err = camera_service_get_status(&status);
    if (err == ESP_OK && status.state == CAMERA_SERVICE_UNAVAILABLE)
    {
        lv_timer_pause(timer);
        (void)_camera_release_view(state);
        _camera_show_missing(state);
        return;
    }
    if (err != ESP_OK || status.state == CAMERA_SERVICE_ERROR)
    {
        _camera_stream_failed(state);
        return;
    }

    if (state->image_bound)
    {
        lv_image_cache_drop(&state->descriptor);
    }
    err = camera_service_acquire_preview(state->session, &state->view);
    if (err == ESP_OK)
    {
        _camera_bind_view(state);
        return;
    }
    if (err == ESP_ERR_NOT_FOUND)
    {
        /* No new frame: keep the currently displayed frame and borrowed view. */
        return;
    }

    _camera_stream_failed(state);
}

static esp_err_t _camera_start_fresh(camera_page_state_t *state)
{
    camera_service_status_t status = {0};
    esp_err_t err = camera_service_get_status(&status);
    if (err != ESP_OK)
    {
        LOG_W("camera status fail: %s", esp_err_to_name(err));
        _camera_set_status(state, CAMERA_STATUS_START_FAILED, true);
        return err;
    }
    if (status.state == CAMERA_SERVICE_UNAVAILABLE)
    {
        _camera_show_missing(state);
        return ESP_OK;
    }

    if (state->timer == NULL)
    {
        state->timer = app_ui_timer_create_passive(_camera_tick,
            CAMERA_TIMER_PERIOD_MS, state);
        if (state->timer == NULL)
        {
            _camera_set_status(state, CAMERA_STATUS_START_FAILED, true);
            return ESP_ERR_NO_MEM;
        }
    }

    state->session = 0U;
    err = camera_service_start(&state->session);
    if (err != ESP_OK)
    {
        state->session = 0U;
        if (err == ESP_ERR_NOT_FOUND)
        {
            _camera_show_missing(state);
        }
        else
        {
            LOG_W("camera start fail: %s", esp_err_to_name(err));
            _camera_set_status(state, CAMERA_STATUS_START_FAILED, true);
        }
        return err;
    }

    _camera_set_status(state, CAMERA_STATUS_STARTING, false);
    lv_timer_resume(state->timer);
    return ESP_OK;
}

static esp_err_t _camera_restart(camera_page_state_t *state)
{
    if (state->session != 0U)
    {
        esp_err_t err = _camera_release_session(state);
        if (err != ESP_OK)
        {
            _camera_set_status(state, CAMERA_STATUS_INTERRUPTED, true);
            return err;
        }
    }
    return _camera_start_fresh(state);
}

static void _camera_retry_cb(lv_event_t *event)
{
    camera_page_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    (void)_camera_restart(state);
}

static void _camera_back_cb(lv_event_t *event)
{
    (void)event;
    app_ui_request_back();
}

static void _camera_mount(const app_manager_page_context_t *context)
{
    camera_page_state_t *state = context->state;
    state->session = 0U;
    state->view = (camera_preview_t)
    {
        0
    };
    state->image_bound = false;

    state->root = lv_obj_create(context->screen);
    lv_obj_remove_style_all(state->root);
    lv_obj_set_pos(state->root, 0, 0);
    lv_obj_set_size(state->root, CAMERA_PREVIEW_WIDTH, CAMERA_PREVIEW_HEIGHT);
    lv_obj_set_style_pad_all(state->root, 0, 0);
    lv_obj_set_style_bg_color(state->root, lv_color_hex(APP_THEME_COLOR_VOID), 0);
    lv_obj_set_style_bg_opa(state->root, LV_OPA_COVER, 0);
    app_ui_make_passive(state->root, false);

    state->preview_image = lv_image_create(state->root);
    lv_obj_set_pos(state->preview_image, 0, 0);
    lv_obj_set_size(state->preview_image, CAMERA_PREVIEW_WIDTH,
                    CAMERA_PREVIEW_HEIGHT);
    app_ui_make_passive(state->preview_image, false);
    lv_obj_set_hidden(state->preview_image, true);

    state->status_label = lv_label_create(state->root);
    lv_obj_set_width(state->status_label, 260);
    lv_obj_set_style_text_align(state->status_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(state->status_label,
                               app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(state->status_label,
                                lv_color_hex(APP_THEME_COLOR_INK), 0);
    lv_obj_align(state->status_label, LV_ALIGN_CENTER, 0, 0);

    state->hint_label = lv_label_create(state->root);
    lv_obj_set_style_text_font(state->hint_label,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->hint_label,
                                lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_label_set_text(state->hint_label, CAMERA_MISSING_HINT);
    lv_obj_align(state->hint_label, LV_ALIGN_CENTER, 0, 32);
    lv_obj_set_hidden(state->hint_label, true);

    state->retry_row = app_ui_button_row_create(state->root, APP_UI_CHIP_HEIGHT);
    lv_obj_set_width(state->retry_row, 144);
    lv_obj_align(state->retry_row, LV_ALIGN_CENTER, 0, 36);
    lv_obj_t *retry = app_ui_button_create(state->retry_row, "重试",
                                           _camera_retry_cb, state);
    if (retry != NULL)
    {
        app_ui_button_set_kind(retry, APP_UI_BUTTON_PRIMARY);
    }
    lv_obj_set_hidden(state->retry_row, true);

    lv_obj_t *back = app_ui_icon_button_create(state->root, APP_IMAGE_UI_BACK,
        LV_SYMBOL_LEFT, APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY,
        _camera_back_cb, NULL);
    if (back != NULL)
    {
        lv_obj_set_pos(back, 16, 12);
    }

    state->timer = NULL;
    _camera_set_status(state, CAMERA_STATUS_STARTING, false);
}

static void _camera_resume(const app_manager_page_context_t *context)
{
    app_manager_pm_hold_display(APP_MANAGER_PM_HOLD_UNTIL_RELEASE);
    (void)_camera_restart(context->state);
}

static esp_err_t _camera_pause(const app_manager_page_context_t *context)
{
    camera_page_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    esp_err_t err = _camera_release_session(state);
    if (err != ESP_OK)
    {
        if (state->status_label != NULL)
        {
            _camera_set_status(state, CAMERA_STATUS_INTERRUPTED, true);
        }
        return err;
    }
    app_manager_pm_hold_display(0U);
    return ESP_OK;
}

static void _camera_unmount(const app_manager_page_context_t *context)
{
    camera_page_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    if (state->root != NULL)
    {
        lv_obj_delete(state->root);
        state->root = NULL;
    }
    state->preview_image = NULL;
    state->status_label = NULL;
    state->hint_label = NULL;
    state->retry_row = NULL;
    state->session = 0U;
    state->view = (camera_preview_t)
    {
        0
    };
}

static const app_manager_page_ops_t s_camera_ops =
{
    .mount = _camera_mount,
    .resume = _camera_resume,
    .pause = _camera_pause,
    .unmount = _camera_unmount,
};

static const app_manager_page_definition_t s_camera_definition =
{
    .ops = &s_camera_ops,
    .memory_size = sizeof(camera_page_state_t),
};

static const app_manager_page_route_t s_camera_routes[] =
{
    {.page_id = "preview", .definition = &s_camera_definition, .user_data = NULL},
};

APP_MANAGER_APP_EXPORT_META(camera, APP_IMAGE_CAMERA_ICON, "相机",
                            APP_MANAGER_ID_CAMERA, "preview",
                            APP_MANAGER_APP_FLAG_NONE, s_camera_routes, 45U,
                            "实时预览");
