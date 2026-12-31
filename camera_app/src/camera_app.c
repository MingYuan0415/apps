#define DBG_TAG "camera_app"
#include "mt_log.h"
#ifdef MT_CAMERA_PROBE
    #include "camera_probe.h"
#endif

#include "album_intent.h"
#include "app_image_ids.h"
#include "app_manager.h"
#include "app_manager_ids.h"
#include "app_theme.h"
#include "app_theme_colors.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "camera_service.h"
#include "photo_service.h"

#include <stdlib.h>
#include <string.h>

#define CAMERA_STATUS_STARTING "正在启动相机"
#define CAMERA_STATUS_MISSING "未检测到摄像头"
#define CAMERA_STATUS_START_FAILED "相机启动失败"
#define CAMERA_STATUS_INTERRUPTED "预览中断"
#define CAMERA_SHUTTER_SIZE 72
#define CAMERA_NOTICE_HOLD_MS 1500U
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    #define CAMERA_RECENT_SIZE 52
    #define CAMERA_THUMB_SIZE 48
#endif

static const app_ui_palette_t s_camera_palette =
{
    .background = 0x000000,
    .surface = 0x121820,
    .sheet = 0x202630,
    .pressed = 0x373F49,
    .ink = 0xFFFFFF,
    .muted = 0xC5CCD4,
    .accent = 0xFFD60A,
};

typedef enum camera_notice
{
    CAMERA_NOTICE_NONE = 0,
    CAMERA_NOTICE_NO_MEDIA,
    CAMERA_NOTICE_CAPTURING,
    CAMERA_NOTICE_SAVING,
    CAMERA_NOTICE_SAVED,
    CAMERA_NOTICE_FAILED,
    CAMERA_NOTICE_MEDIA_FULL,
} camera_notice_t;

typedef struct camera_page_state
{
    lv_obj_t *root;
    lv_obj_t *preview_image;
    lv_obj_t *status_label;
    lv_obj_t *hint_label;
    lv_obj_t *retry_row;
    lv_obj_t *shutter;
    lv_obj_t *notice_label;
    camera_service_capabilities_t capabilities;
    lv_obj_t *options;
    lv_obj_t *flash;
    lv_obj_t *mirror;
    bool flash_enabled;
    bool mirrored;
    bool mirror_pending;
    lv_timer_t *timer;
    lv_image_dsc_t descriptor;
    camera_preview_t view;
    photo_job_t *job;
    uint32_t session;
    uint32_t notice_deadline;
    uint32_t flash_generation;
    camera_notice_t notice;
    bool image_bound;
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    lv_obj_t *recent;
    lv_obj_t *thumb_image;
    lv_image_dsc_t thumb_descriptor;
    uint16_t *thumb_pixels;
    uint16_t *pending_pixels;
    album_intent_t shot_intent;
    bool thumb_bound;
#endif
} camera_page_state_t;

_Static_assert(CAMERA_PREVIEW_WIDTH == PHOTO_CAPTURE_WIDTH &&
               CAMERA_PREVIEW_HEIGHT == PHOTO_CAPTURE_HEIGHT, "Preview and PNG dimensions differ");
_Static_assert(sizeof(camera_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Camera page state exceeds lifecycle arena slot");

#if defined(MT_PRODUCT_HAS_ALBUM_APP)
_Static_assert(sizeof(album_intent_t) <= APP_MANAGER_TYPED_BLOB_PAYLOAD_BYTES,
               "Album intent exceeds typed blob payload");

static void _camera_discard_pending(camera_page_state_t *state)
{
    if (state->pending_pixels != NULL)
    {
        free(state->pending_pixels);
        state->pending_pixels = NULL;
    }
}

static uint16_t *_camera_sample_thumbnail(const uint16_t *pixels)
{
    /* A square crop keeps the center of the captured portrait undistorted. */
    uint16_t *thumb = malloc((size_t)CAMERA_THUMB_SIZE * CAMERA_THUMB_SIZE *
                             sizeof(uint16_t));
    if (thumb == NULL)
    {
        return NULL;
    }
    for (int32_t y = 0; y < CAMERA_THUMB_SIZE; ++y)
    {
        uint32_t sy = (CAMERA_PREVIEW_HEIGHT - CAMERA_PREVIEW_WIDTH) / 2U +
                      (uint32_t)y * CAMERA_PREVIEW_WIDTH / CAMERA_THUMB_SIZE;
        for (int32_t x = 0; x < CAMERA_THUMB_SIZE; ++x)
        {
            uint32_t sx = (uint32_t)((x * CAMERA_PREVIEW_WIDTH) / CAMERA_THUMB_SIZE);
            thumb[y * CAMERA_THUMB_SIZE + x] = pixels[sy * CAMERA_PREVIEW_WIDTH + sx];
        }
    }
    return thumb;
}

static void _camera_unbind_thumb(camera_page_state_t *state)
{
    if (state->thumb_bound && state->thumb_image != NULL)
    {
        lv_image_set_src(state->thumb_image, NULL);
    }
    if (state->thumb_bound)
    {
        lv_image_cache_drop(&state->thumb_descriptor);
    }
    state->thumb_bound = false;
    memset(&state->thumb_descriptor, 0, sizeof(state->thumb_descriptor));
}

static void _camera_bind_thumb(camera_page_state_t *state)
{
    if (state->thumb_pixels == NULL || state->thumb_image == NULL)
    {
        return;
    }
    state->thumb_descriptor = (lv_image_dsc_t)
    {
        .header =
        {
            .magic = LV_IMAGE_HEADER_MAGIC,
            .cf = LV_COLOR_FORMAT_RGB565,
            .w = CAMERA_THUMB_SIZE,
            .h = CAMERA_THUMB_SIZE,
            .stride = CAMERA_THUMB_SIZE * sizeof(uint16_t),
        },
        .data_size = CAMERA_THUMB_SIZE * CAMERA_THUMB_SIZE * sizeof(uint16_t),
        .data = (const uint8_t *)state->thumb_pixels,
    };
    state->thumb_bound = true;
    lv_image_set_src(state->thumb_image, &state->thumb_descriptor);
    lv_obj_invalidate(state->thumb_image);
}

static bool _camera_shot_valid(const camera_page_state_t *state)
{
    if (state->thumb_pixels == NULL)
    {
        return false;
    }
    uint32_t generation = photo_service_generation();
    return generation != 0U && generation == state->shot_intent.generation &&
           photo_service_revision() == state->shot_intent.revision;
}

static void _camera_update_shot_target(camera_page_state_t *state)
{
    if (state->recent == NULL)
    {
        return;
    }
    lv_obj_set_hidden(state->recent, !_camera_shot_valid(state));
}

static void _camera_commit_shot(camera_page_state_t *state,
                                const photo_result_t *result)
{
    if (state->pending_pixels == NULL ||
            strnlen(result->name, sizeof(state->shot_intent.name)) >= sizeof(state->shot_intent.name))
    {
        _camera_discard_pending(state);
        return;
    }
    _camera_unbind_thumb(state);
    uint16_t *old_pixels = state->thumb_pixels;
    state->thumb_pixels = state->pending_pixels;
    state->pending_pixels = NULL;
    free(old_pixels);

    state->shot_intent.generation = result->generation;
    state->shot_intent.revision = result->revision;
    memcpy(state->shot_intent.name, result->name, strlen(result->name) + 1U);
    _camera_bind_thumb(state);
    _camera_update_shot_target(state);
}
#endif

static void _camera_apply_notice(camera_page_state_t *state, camera_notice_t notice)
{
    static const char *const messages[] =
    {
        [CAMERA_NOTICE_NO_MEDIA] = "请先挂载 SD 卡",
        [CAMERA_NOTICE_CAPTURING] = "拍摄中",
        [CAMERA_NOTICE_SAVING] = "保存中",
        [CAMERA_NOTICE_SAVED] = "已保存",
        [CAMERA_NOTICE_FAILED] = "保存失败",
        [CAMERA_NOTICE_MEDIA_FULL] = "SD 卡已满",
    };
    if (state->notice == notice)
    {
        return;
    }
    state->notice = notice;
    if (notice != CAMERA_NOTICE_NONE)
    {
        const char *text = messages[notice];
        if (app_ui_has_internal_storage())
        {
            if (notice == CAMERA_NOTICE_NO_MEDIA)
            {
                text = "请先挂载内置存储";
            }
            else if (notice == CAMERA_NOTICE_MEDIA_FULL)
            {
                text = "内置存储已满";
            }
        }
        lv_label_set_text(state->notice_label, text);
    }
    lv_obj_set_hidden(state->notice_label, notice == CAMERA_NOTICE_NONE);
}

static void _camera_hide_overlay(camera_page_state_t *state)
{
    /* The worker owns an accepted save. Keep its receipt for the next foreground tick. */
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    if (state->recent != NULL)
    {
        lv_obj_set_hidden(state->recent, true);
    }
#endif
    if (state->options != NULL)
    {
        lv_obj_set_hidden(state->options, true);
    }
    state->flash_generation = 0U;
    _camera_apply_notice(state, CAMERA_NOTICE_NONE);
    lv_obj_set_hidden(state->shutter, true);
}

static bool _camera_shutter_busy(const camera_page_state_t *state)
{
    return state->job != NULL || state->mirror_pending || state->flash_generation != 0U;
}

static void _camera_sync_ui(camera_page_state_t *state)
{
    const uint32_t generation = photo_service_generation();
    const photo_result_t *result = photo_service_poll(state->job);
    if (result != NULL)
    {
        bool saved = result->error == ESP_OK && result->generation == generation;
        if (saved)
        {
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
            _camera_commit_shot(state, result);
#endif
            _camera_apply_notice(state, CAMERA_NOTICE_SAVED);
        }
        else
        {
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
            _camera_discard_pending(state);
#endif
            _camera_apply_notice(state, result->error == ESP_ERR_INVALID_SIZE
                                 ? CAMERA_NOTICE_MEDIA_FULL : CAMERA_NOTICE_FAILED);
        }
        state->notice_deadline = lv_tick_get() + CAMERA_NOTICE_HOLD_MS;
        photo_service_release(&state->job);
    }

    if (state->flash_generation != 0U)
    {
        _camera_apply_notice(state, CAMERA_NOTICE_CAPTURING);
    }
    else if (state->job != NULL)
    {
        _camera_apply_notice(state, CAMERA_NOTICE_SAVING);
    }
    else if (generation == 0U)
    {
        _camera_apply_notice(state, CAMERA_NOTICE_NO_MEDIA);
    }
    else if (state->notice == CAMERA_NOTICE_NO_MEDIA || state->notice == CAMERA_NOTICE_SAVING ||
             (int32_t)(lv_tick_get() - state->notice_deadline) >= 0)
    {
        _camera_apply_notice(state, CAMERA_NOTICE_NONE);
    }
    if (_camera_shutter_busy(state) || generation == 0U)
    {
        lv_obj_add_state(state->shutter, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_remove_state(state->shutter, LV_STATE_DISABLED);
    }
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    _camera_update_shot_target(state);
#endif
}

static void _camera_set_status(camera_page_state_t *state, const char *text,
                               bool can_retry)
{
    _camera_hide_overlay(state);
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
    lv_obj_set_hidden(state->shutter, false);
    if (state->options != NULL)
    {
        lv_obj_set_hidden(state->options, false);
    }
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    _camera_update_shot_target(state);
#endif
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

static void _camera_save_view(camera_page_state_t *state);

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
        state->mirror_pending = false;
        if (state->view.flash && state->flash_generation != 0U)
        {
            const uint32_t generation = state->flash_generation;
            state->flash_generation = 0U;
            if (generation == photo_service_generation())
            {
                _camera_save_view(state);
            }
            else
            {
                state->notice_deadline = lv_tick_get() + CAMERA_NOTICE_HOLD_MS;
                _camera_apply_notice(state, CAMERA_NOTICE_FAILED);
            }
        }
#ifdef MT_CAMERA_PROBE
        if (camera_probe_view(state->view.sequence, state->view.pixels) &&
                state->job == NULL && !lv_obj_has_state(state->shutter, LV_STATE_DISABLED))
        {
            lv_obj_send_event(state->shutter, LV_EVENT_CLICKED, NULL);
        }
#endif
    }
    else if (err != ESP_ERR_NOT_FOUND)
    {
        _camera_stream_failed(state);
        return;
    }
    if (state->image_bound)
    {
        lv_timer_set_period(timer, err == ESP_OK ? state->capabilities.next_frame_ms :
                            state->capabilities.retry_frame_ms);
        _camera_sync_ui(state);
    }
}

static void _camera_option(lv_obj_t *button, const char *text, bool enabled)
{
    app_ui_button_set_text(button, text);
    lv_obj_set_style_text_color(button, lv_color_hex(enabled ? s_camera_palette.accent :
            s_camera_palette.ink), 0);
}

static void _camera_option_cb(lv_event_t *event)
{
    camera_page_state_t *state = lv_event_get_user_data(event);
    if (!state->image_bound || state->flash_generation != 0U)
    {
        return;
    }
    if (lv_event_get_current_target(event) == state->flash)
    {
        state->flash_enabled = !state->flash_enabled;
        _camera_option(state->flash, state->flash_enabled ? "补光 开" : "补光 关", state->flash_enabled);
    }
    else if (camera_service_set_mirror(state->session, !state->mirrored) == ESP_OK)
    {
        state->mirrored = !state->mirrored;
        state->mirror_pending = true;
        lv_obj_add_state(state->shutter, LV_STATE_DISABLED);
        _camera_option(state->mirror, state->mirrored ? "镜像 开" : "镜像 关", state->mirrored);
    }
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
            state->capabilities.initial_poll_ms, state);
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

    lv_timer_set_period(state->timer, state->capabilities.initial_poll_ms);
    state->flash_enabled = false;
    state->mirrored = false;
    state->mirror_pending = false;
    if (state->flash != NULL)
    {
        _camera_option(state->flash, "补光 关", false);
    }
    if (state->mirror != NULL)
    {
        _camera_option(state->mirror, "镜像 关", false);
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

#if defined(MT_PRODUCT_HAS_ALBUM_APP)
static void _camera_album_cb(lv_event_t *event)
{
    (void)event;
    app_ui_request_open_page(APP_MANAGER_ID_ALBUM, "main");
}

static void _camera_album_intent_done(esp_err_t result, void *context)
{
    (void)context;
    if (result != ESP_OK)
    {
        LOG_W("album open fail: %s", esp_err_to_name(result));
    }
}

static void _camera_recent_cb(lv_event_t *event)
{
    camera_page_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !_camera_shot_valid(state))
    {
        return;
    }
    app_manager_nav_request_t request =
    {
        0
    };
    request.operation = APP_MANAGER_NAV_OP_OPEN_PAGE;
    request.app_id = APP_MANAGER_ID_ALBUM;
    request.page_id = "main";
    request.has_arguments = true;
    request.arguments.version = APP_MANAGER_TYPED_BLOB_VERSION;
    request.arguments.type = ALBUM_INTENT_CAPTURE;
    request.arguments.size = (uint16_t)sizeof(album_intent_t);
    request.arguments.reserved = 0U;
    memcpy(request.arguments.payload, &state->shot_intent,
           sizeof(state->shot_intent));
    esp_err_t err = app_manager_navigate_async(&request,
        _camera_album_intent_done, NULL);
    if (err != ESP_OK)
    {
        LOG_W("album intent fail: %s", esp_err_to_name(err));
    }
}
#endif

static void _camera_shutter_cb(lv_event_t *event)
{
    camera_page_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || _camera_shutter_busy(state) || !state->image_bound ||
            state->view.pixels == NULL)
    {
        return;
    }
    const uint32_t generation = photo_service_generation();
    if (generation == 0U)
    {
        _camera_sync_ui(state);
        return;
    }
    if (state->flash_enabled)
    {
        if (camera_service_request_flash(state->session) == ESP_OK)
        {
            state->flash_generation = generation;
        }
        else
        {
            state->notice_deadline = lv_tick_get() + CAMERA_NOTICE_HOLD_MS;
            _camera_apply_notice(state, CAMERA_NOTICE_FAILED);
        }
        _camera_sync_ui(state);
        return;
    }
    _camera_save_view(state);
    _camera_sync_ui(state);
}

static void _camera_save_view(camera_page_state_t *state)
{
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    _camera_discard_pending(state);
    state->pending_pixels = _camera_sample_thumbnail(state->view.pixels);
#endif
    esp_err_t err = photo_service_save(&state->job, state->view.pixels);
    if (err != ESP_OK)
    {
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
        _camera_discard_pending(state);
#endif
        LOG_W("photo save fail: %s", esp_err_to_name(err));
        state->notice_deadline = lv_tick_get() + CAMERA_NOTICE_HOLD_MS;
        _camera_apply_notice(state, err == ESP_ERR_INVALID_SIZE
                             ? CAMERA_NOTICE_MEDIA_FULL : CAMERA_NOTICE_FAILED);
    }
}

static void _camera_overlay(lv_obj_t *object)
{
    lv_obj_set_style_bg_color(object, lv_color_hex(s_camera_palette.surface), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_80, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(s_camera_palette.ink), 0);
    lv_obj_set_style_radius(object, 12, 0);
}

static void _camera_mount_controls(camera_page_state_t *state)
{
    if (state->capabilities.flash || state->capabilities.mirror)
    {
        state->options = app_ui_button_row_create(state->root, APP_UI_CHIP_HEIGHT);
        lv_obj_set_width(state->options, state->capabilities.flash && state->capabilities.mirror ? 244 : 120);
        lv_obj_align(state->options, LV_ALIGN_TOP_MID, 0,
                     app_ui_safe_edge(APP_UI_SAFE_TOP, 16));
        if (state->capabilities.flash)
        {
            state->flash = app_ui_button_create(state->options, "补光 关", _camera_option_cb, state);
            _camera_overlay(state->flash);
        }
        if (state->capabilities.mirror)
        {
            state->mirror = app_ui_button_create(state->options, "镜像 关", _camera_option_cb, state);
            _camera_overlay(state->mirror);
        }
        lv_obj_set_hidden(state->options, true);
    }
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    lv_obj_t *album = app_ui_button_row_create(state->root, APP_UI_CHIP_HEIGHT);
    lv_obj_set_width(album, 84);
    lv_obj_align(album, LV_ALIGN_BOTTOM_RIGHT,
                 -app_ui_safe_edge(APP_UI_SAFE_RIGHT, 16), -32);
    lv_obj_t *open = app_ui_button_create(album, "相册", _camera_album_cb, NULL);
    _camera_overlay(open);
    lv_obj_set_style_radius(open, 12, LV_STATE_PRESSED);

    lv_obj_t *recent = lv_button_create(state->root);
    state->recent = recent;
    app_ui_click_only(recent);
    lv_obj_remove_style_all(recent);
    lv_obj_set_size(recent, CAMERA_RECENT_SIZE, CAMERA_RECENT_SIZE);
    lv_obj_align(recent, LV_ALIGN_BOTTOM_LEFT, 24, -32);
    lv_obj_set_style_radius(recent, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_clip_corner(recent, true, 0);
    lv_obj_set_style_bg_color(recent, lv_color_hex(s_camera_palette.sheet), 0);
    lv_obj_set_style_bg_opa(recent, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(recent, 2, 0);
    lv_obj_set_style_border_color(recent, lv_color_hex(s_camera_palette.ink), 0);
    lv_obj_set_style_bg_color(recent, lv_color_hex(s_camera_palette.accent),
                              LV_STATE_PRESSED);
    lv_obj_set_style_border_color(recent, lv_color_hex(s_camera_palette.accent),
                                  LV_STATE_PRESSED);
    lv_obj_set_style_opa(recent, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_add_event_cb(recent, _camera_recent_cb, LV_EVENT_CLICKED, state);
    lv_obj_t *thumb = lv_image_create(recent);
    state->thumb_image = thumb;
    lv_obj_set_size(thumb, CAMERA_THUMB_SIZE, CAMERA_THUMB_SIZE);
    lv_obj_set_style_radius(thumb, 10, 0);
    app_ui_make_passive(thumb, false);
    lv_obj_center(thumb);
    lv_obj_set_hidden(recent, true);
    if (state->thumb_pixels != NULL)
    {
        _camera_bind_thumb(state);
    }
#endif

    lv_obj_t *shutter = lv_button_create(state->root);
    state->shutter = shutter;
    app_ui_click_only(shutter);
    lv_obj_remove_style_all(shutter);
    lv_obj_set_size(shutter, CAMERA_SHUTTER_SIZE, CAMERA_SHUTTER_SIZE);
    lv_obj_align(shutter, LV_ALIGN_BOTTOM_MID, 0,
                 -app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 22));
    lv_obj_set_style_radius(shutter, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(shutter, lv_color_hex(s_camera_palette.surface), 0);
    lv_obj_set_style_bg_color(shutter, lv_color_hex(s_camera_palette.accent), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(shutter, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(shutter, 3, 0);
    lv_obj_set_style_border_color(shutter, lv_color_hex(s_camera_palette.ink), 0);
    lv_obj_set_style_border_color(shutter, lv_color_hex(s_camera_palette.accent), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(shutter, 7, LV_STATE_PRESSED);
    lv_obj_set_style_opa(shutter, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_add_event_cb(shutter, _camera_shutter_cb, LV_EVENT_CLICKED, state);
    lv_obj_t *disc = lv_obj_create(shutter);
    lv_obj_remove_style_all(disc);
    lv_obj_set_size(disc, 56, 56);
    lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(disc, lv_color_hex(s_camera_palette.ink), 0);
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
    app_ui_make_passive(disc, false);
    lv_obj_center(disc);

    lv_obj_t *label = lv_label_create(state->root);
    state->notice_label = label;
    lv_obj_set_style_text_font(label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    _camera_overlay(label);
    lv_obj_set_style_pad_hor(label, 14, 0);
    lv_obj_set_style_pad_ver(label, 6, 0);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -104);
    app_ui_make_passive(label, false);
    lv_obj_set_hidden(label, true);
}

static void _camera_mount(const app_manager_page_context_t *context)
{
    camera_page_state_t *state = context->state;
    state->capabilities = camera_service_get_capabilities();
    state->session = 0U;
    state->view = (camera_preview_t)
    {
        0
    };
    state->image_bound = false;
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    state->recent = NULL;
    state->thumb_image = NULL;
    state->thumb_bound = false;
#endif

    state->root = app_ui_root_create(context->screen, s_camera_palette.background);
    app_ui_palette_bind(state->root, &s_camera_palette);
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
                                lv_color_hex(s_camera_palette.ink), 0);
    lv_obj_align(state->status_label, LV_ALIGN_CENTER, 0, 0);

    state->hint_label = lv_label_create(state->root);
    lv_obj_set_style_text_font(state->hint_label,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->hint_label,
                                lv_color_hex(s_camera_palette.muted), 0);
    if (state->capabilities.left_connector != NULL)
    {
        lv_label_set_text_fmt(state->hint_label, "关机后将摄像头插入左侧 %s", state->capabilities.left_connector);
    }
    else
    {
        lv_label_set_text(state->hint_label, "关机检查排线后再开机");
    }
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

    lv_obj_t *back = app_ui_back_create(state->root, s_camera_palette.ink);
    if (back != NULL)
    {
        _camera_overlay(back);
        lv_obj_set_pos(back, app_ui_safe_edge(APP_UI_SAFE_LEFT, 16),
                       app_ui_safe_edge(APP_UI_SAFE_TOP, 12));
    }

    _camera_mount_controls(state);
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
    _camera_hide_overlay(state);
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
    _camera_hide_overlay(state);
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    _camera_unbind_thumb(state);
#endif
    if (state->root != NULL)
    {
        lv_obj_delete(state->root);
        state->root = NULL;
    }
    state->preview_image = NULL;
    state->status_label = NULL;
    state->hint_label = NULL;
    state->retry_row = NULL;
    state->shutter = NULL;
    state->notice_label = NULL;
    state->options = NULL;
    state->flash = NULL;
    state->mirror = NULL;
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    state->recent = NULL;
    state->thumb_image = NULL;
#endif
    state->session = 0U;
    state->view = (camera_preview_t)
    {
        0
    };
    state->image_bound = false;
}

static esp_err_t _camera_stop(const app_manager_page_context_t *context)
{
    camera_page_state_t *state = context->state;
    photo_service_release(&state->job);
#if defined(MT_PRODUCT_HAS_ALBUM_APP)
    _camera_discard_pending(state);
    free(state->thumb_pixels);
    state->thumb_pixels = NULL;
#endif
    return ESP_OK;
}

static const app_manager_page_ops_t s_camera_ops =
{
    .mount = _camera_mount,
    .resume = _camera_resume,
    .pause = _camera_pause,
    .unmount = _camera_unmount,
    .stop = _camera_stop,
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
