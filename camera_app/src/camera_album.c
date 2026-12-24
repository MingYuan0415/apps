#include "camera_album.h"

#include <string.h>

#include "app_image_ids.h"
#include "app_theme.h"
#include "app_theme_colors.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "camera_photo.h"

#define ALBUM_WIDTH 320
#define ALBUM_HEIGHT 480
#define ALBUM_TIMER_MS 80U
#define ALBUM_BUTTON_SIZE APP_UI_CHIP_HEIGHT
#define ALBUM_MARGIN 16
#define ALBUM_TOP_Y 12
#define ALBUM_BOTTOM_Y 412
#define ALBUM_NAME_WIDTH 168

#define ALBUM_TITLE_TEXT "相册"
#define ALBUM_LOADING_TEXT "正在加载"
#define ALBUM_NO_SD_TEXT "请先挂载 SD 卡"
#define ALBUM_EMPTY_TEXT "暂无照片"
#define ALBUM_EMPTY_HINT "SD / DCIM"
#define ALBUM_INVALID_TEXT "无法显示图片"

typedef struct camera_album_state
{
    lv_obj_t *root;
    lv_obj_t *image;
    lv_obj_t *status_label;
    lv_obj_t *hint_label;
    lv_obj_t *back_button;
    lv_obj_t *title_pill;
    lv_obj_t *refresh_button;
    lv_obj_t *prev_button;
    lv_obj_t *next_button;
    lv_obj_t *name_label;
    lv_timer_t *timer;
    lv_image_dsc_t descriptor;
    camera_photo_t *job;
    char cursor[CAMERA_PHOTO_NAME_BYTES];
    uint32_t generation;
    uint32_t count;
    int pending_direction;
    bool image_bound;
    bool loading;
    bool chrome_visible;
} camera_album_state_t;

_Static_assert(sizeof(camera_album_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Camera album state exceeds lifecycle arena slot");

static void _album_sync_ui(camera_album_state_t *state)
{
    const bool chrome = state->chrome_visible;
    lv_obj_set_hidden(state->back_button, !chrome);
    lv_obj_set_hidden(state->title_pill, !chrome);
    lv_obj_set_hidden(state->refresh_button, !chrome || state->generation == 0U);

    const bool show_arrows = chrome && state->count > 1U;
    lv_obj_set_hidden(state->prev_button, !show_arrows);
    lv_obj_set_hidden(state->next_button, !show_arrows);
    lv_obj_set_hidden(state->name_label, !chrome || state->cursor[0] == '\0');
}

static void _album_status(camera_album_state_t *state, const char *text,
                          bool show_hint)
{
    app_ui_label_set_text_if(state->status_label, text);
    lv_obj_set_hidden(state->status_label, false);
    app_ui_label_set_text_if(state->hint_label, show_hint ? ALBUM_EMPTY_HINT : "");
    lv_obj_set_hidden(state->hint_label, !show_hint);
    lv_obj_set_hidden(state->image, true);
}

static void _album_unbind(camera_album_state_t *state)
{
    if (state->image_bound)
    {
        lv_image_set_src(state->image, NULL);
        lv_image_cache_drop(&state->descriptor);
        state->image_bound = false;
    }
    memset(&state->descriptor, 0, sizeof(state->descriptor));
}

static void _album_drop_image_job(camera_album_state_t *state)
{
    _album_unbind(state);
    camera_photo_release(&state->job);
    state->loading = false;
}

static void _album_attempt(camera_album_state_t *state, int direction)
{
    if (state->timer == NULL)
    {
        state->loading = false;
        state->chrome_visible = true;
        _album_status(state, ALBUM_INVALID_TEXT, false);
        _album_sync_ui(state);
        return;
    }

    esp_err_t err = camera_photo_load(&state->job, state->cursor, direction);
    state->loading = true;
    if (err == ESP_OK || err == ESP_ERR_TIMEOUT)
    {
        state->pending_direction = direction;
        _album_status(state, ALBUM_LOADING_TEXT, false);
    }
    else
    {
        state->loading = false;
        state->chrome_visible = true;
        _album_status(state,
                      state->generation == 0U ? ALBUM_NO_SD_TEXT : ALBUM_INVALID_TEXT,
                      false);
    }
    _album_sync_ui(state);
}

static void _album_begin_load(camera_album_state_t *state, int direction)
{
    _album_drop_image_job(state);
    _album_attempt(state, direction);
}

static void _album_bind_result(camera_album_state_t *state,
                               const camera_photo_result_t *result)
{
    state->descriptor = (lv_image_dsc_t)
    {
        .header =
        {
            .magic = LV_IMAGE_HEADER_MAGIC,
            .cf = LV_COLOR_FORMAT_RGB565,
            .w = result->width,
            .h = result->height,
            .stride = (uint16_t)(result->width * sizeof(uint16_t)),
        },
        .data_size = (uint32_t)result->width * result->height * sizeof(uint16_t),
        .data = (const uint8_t *)result->pixels,
    };
    lv_obj_set_size(state->image, result->width, result->height);
    lv_obj_align(state->image, LV_ALIGN_CENTER, 0, 0);
    lv_image_set_src(state->image, &state->descriptor);
    lv_obj_invalidate(state->image);
    state->image_bound = true;
    lv_obj_set_hidden(state->status_label, true);
    lv_obj_set_hidden(state->hint_label, true);
    lv_obj_set_hidden(state->image, false);
}

static void _album_poll_result(camera_album_state_t *state)
{
    const camera_photo_result_t *result = camera_photo_poll(state->job);
    if (result == NULL)
    {
        return;
    }

    const esp_err_t err = result->error;
    state->count = result->count;
    memcpy(state->cursor, result->name, sizeof(state->cursor));
    app_ui_label_set_text_if(state->name_label, state->cursor);
    state->loading = false;

    if (err == ESP_OK && result->generation == state->generation)
    {
        /* Job ownership keeps result->pixels alive while the image is bound. */
        _album_bind_result(state, result);
    }
    else
    {
        camera_photo_release(&state->job);
        state->chrome_visible = true;
        /* Keep the selection and paging controls when one file fails to decode. */
        if (err == ESP_ERR_NOT_FOUND)
        {
            _album_status(state, ALBUM_EMPTY_TEXT, true);
        }
        else
        {
            _album_status(state, state->generation == 0U ?
                          ALBUM_NO_SD_TEXT : ALBUM_INVALID_TEXT, false);
        }
    }
    _album_sync_ui(state);
}

static void _album_tick(lv_timer_t *timer)
{
    camera_album_state_t *state = lv_timer_get_user_data(timer);
    if (state == NULL)
    {
        return;
    }

    const uint32_t generation = camera_photo_generation();
    if (generation != state->generation)
    {
        _album_drop_image_job(state);
        state->generation = generation;
        state->count = 0U;
        state->cursor[0] = '\0';
        state->chrome_visible = true;
        app_ui_label_set_text_if(state->name_label, "");
        if (generation == 0U)
        {
            _album_status(state, ALBUM_NO_SD_TEXT, false);
            _album_sync_ui(state);
            return;
        }
        _album_attempt(state, 0);
        return;
    }

    if (state->loading && state->job == NULL)
    {
        _album_attempt(state, state->pending_direction);
    }
    else if (state->job != NULL && state->loading)
    {
        _album_poll_result(state);
    }
}

static void _album_back_cb(lv_event_t *event)
{
    (void)event;
    app_ui_request_back();
}

static void _album_page(camera_album_state_t *state, int direction)
{
    if (state->loading || state->count <= 1U ||
            camera_photo_generation() == 0U)
    {
        return;
    }
    _album_begin_load(state, direction);
}

static void _album_prev_cb(lv_event_t *event)
{
    _album_page(lv_event_get_user_data(event), -1);
}

static void _album_next_cb(lv_event_t *event)
{
    _album_page(lv_event_get_user_data(event), 1);
}

static void _album_refresh_cb(lv_event_t *event)
{
    camera_album_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->loading ||
            camera_photo_generation() == 0U)
    {
        return;
    }
    if (state->timer == NULL)
    {
        state->timer = app_ui_timer_create_passive(_album_tick, ALBUM_TIMER_MS, state);
        if (state->timer != NULL)
        {
            lv_timer_resume(state->timer);
        }
    }
    _album_begin_load(state, 0);
}

static void _album_root_tap_cb(lv_event_t *event)
{
    camera_album_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->image_bound || lv_event_get_target(event) != state->root)
    {
        return;
    }
    state->chrome_visible = !state->chrome_visible;
    _album_sync_ui(state);
}

static lv_obj_t *_album_pill(lv_obj_t *parent, int32_t width,
                             int32_t x, int32_t y, const char *text,
                             const lv_font_t *font)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_remove_style_all(label);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_size(label, width, APP_UI_CHIP_HEIGHT);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_style_radius(label, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(label, lv_color_hex(APP_THEME_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(label, 8, 0);
    lv_obj_set_style_pad_ver(label, (APP_UI_CHIP_HEIGHT - lv_font_get_line_height(font)) / 2, 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_THEME_COLOR_INK), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, text);
    app_ui_make_passive(label, false);
    return label;
}

static void _album_mount(const app_manager_page_context_t *context)
{
    camera_album_state_t *state = context->state;
    state->chrome_visible = true;

    state->root = lv_obj_create(context->screen);
    lv_obj_remove_style_all(state->root);
    lv_obj_set_pos(state->root, 0, 0);
    lv_obj_set_size(state->root, ALBUM_WIDTH, ALBUM_HEIGHT);
    lv_obj_set_style_bg_color(state->root, lv_color_hex(APP_THEME_COLOR_VOID), 0);
    lv_obj_set_style_bg_opa(state->root, LV_OPA_COVER, 0);
    app_ui_make_passive(state->root, false);
    lv_obj_set_clickable(state->root, true);
    app_ui_click_only(state->root);
    lv_obj_add_event_cb(state->root, _album_root_tap_cb, LV_EVENT_CLICKED, state);

    state->image = lv_image_create(state->root);
    lv_obj_set_size(state->image, 0, 0);
    app_ui_make_passive(state->image, false);
    lv_obj_set_hidden(state->image, true);

    state->status_label = lv_label_create(state->root);
    lv_obj_set_width(state->status_label, 280);
    lv_obj_set_style_text_font(state->status_label,
                               app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(state->status_label,
                                lv_color_hex(APP_THEME_COLOR_INK), 0);
    lv_obj_set_style_text_align(state->status_label, LV_TEXT_ALIGN_CENTER, 0);
    app_ui_make_passive(state->status_label, false);
    lv_obj_align(state->status_label, LV_ALIGN_CENTER, 0, -12);

    state->hint_label = lv_label_create(state->root);
    lv_obj_set_style_text_font(state->hint_label,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->hint_label,
                                lv_color_hex(APP_THEME_COLOR_INK), 0);
    app_ui_make_passive(state->hint_label, false);
    lv_obj_align(state->hint_label, LV_ALIGN_CENTER, 0, 24);
    lv_obj_set_hidden(state->hint_label, true);

    state->back_button = app_ui_icon_button_create(state->root, APP_IMAGE_UI_BACK,
        LV_SYMBOL_LEFT, ALBUM_BUTTON_SIZE, APP_UI_BUTTON_SECONDARY,
        _album_back_cb, NULL);
    if (state->back_button != NULL)
    {
        lv_obj_set_pos(state->back_button, ALBUM_MARGIN, ALBUM_TOP_Y);
    }

    state->title_pill = _album_pill(state->root, 112,
                                    (ALBUM_WIDTH - 112) / 2, ALBUM_TOP_Y, ALBUM_TITLE_TEXT,
                                    app_ui_font(APP_THEME_FONT_BODY));

    state->refresh_button = app_ui_icon_button_create(state->root,
        APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH, ALBUM_BUTTON_SIZE,
        APP_UI_BUTTON_SECONDARY, _album_refresh_cb, state);
    if (state->refresh_button != NULL)
    {
        lv_obj_set_pos(state->refresh_button,
                       ALBUM_WIDTH - ALBUM_MARGIN - ALBUM_BUTTON_SIZE,
                       ALBUM_TOP_Y);
    }

    state->prev_button = app_ui_icon_button_create(state->root,
        APP_IMAGE_UI_CHEVRON_LEFT, LV_SYMBOL_LEFT, ALBUM_BUTTON_SIZE,
        APP_UI_BUTTON_SECONDARY, _album_prev_cb, state);
    if (state->prev_button != NULL)
    {
        lv_obj_set_pos(state->prev_button, ALBUM_MARGIN, ALBUM_BOTTOM_Y);
    }

    state->next_button = app_ui_icon_button_create(state->root,
        APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, ALBUM_BUTTON_SIZE,
        APP_UI_BUTTON_SECONDARY, _album_next_cb, state);
    if (state->next_button != NULL)
    {
        lv_obj_set_pos(state->next_button,
                       ALBUM_WIDTH - ALBUM_MARGIN - ALBUM_BUTTON_SIZE,
                       ALBUM_BOTTOM_Y);
    }

    state->name_label = _album_pill(state->root, ALBUM_NAME_WIDTH,
                                    (ALBUM_WIDTH - ALBUM_NAME_WIDTH) / 2,
                                    ALBUM_BOTTOM_Y,
                                    "", app_ui_font(APP_THEME_FONT_SMALL));

    _album_status(state, ALBUM_LOADING_TEXT, false);
    _album_sync_ui(state);
}

static void _album_resume(const app_manager_page_context_t *context)
{
    camera_album_state_t *state = context->state;
    app_manager_pm_hold_display(APP_MANAGER_PM_HOLD_UNTIL_RELEASE);
    _album_drop_image_job(state);

    if (state->timer == NULL)
    {
        state->timer = app_ui_timer_create_passive(_album_tick, ALBUM_TIMER_MS, state);
    }

    const uint32_t generation = camera_photo_generation();
    if (generation != state->generation)
    {
        state->chrome_visible = true;
    }
    const bool keep_selection = generation != 0U &&
                                generation == state->generation &&
                                state->cursor[0] != '\0';
    state->generation = generation;
    state->count = 0U;
    if (!keep_selection)
    {
        state->cursor[0] = '\0';
        app_ui_label_set_text_if(state->name_label, "");
    }

    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
    }
    if (generation == 0U)
    {
        _album_status(state, ALBUM_NO_SD_TEXT, false);
        _album_sync_ui(state);
        return;
    }
    _album_attempt(state, 0);
}

static esp_err_t _album_pause(const app_manager_page_context_t *context)
{
    camera_album_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    _album_drop_image_job(state);
    app_manager_pm_hold_display(0U);
    return ESP_OK;
}

static void _album_unmount(const app_manager_page_context_t *context)
{
    camera_album_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    _album_drop_image_job(state);
    lv_obj_delete(state->root);
    state->root = NULL;
}

static const app_manager_page_ops_t s_camera_album_ops =
{
    .mount = _album_mount,
    .resume = _album_resume,
    .pause = _album_pause,
    .unmount = _album_unmount,
};

const app_manager_page_definition_t camera_album_definition =
{
    .ops = &s_camera_album_ops,
    .memory_size = sizeof(camera_album_state_t),
};
