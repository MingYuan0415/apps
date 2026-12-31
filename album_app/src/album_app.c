#include "album_grid.h"
#include "album_intent.h"
#include "app_image_ids.h"
#include "app_manager.h"
#include "app_manager_ids.h"
#include "app_theme.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "file_service.h"
#include "photo_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ALBUM_INTENT_SELECTION 0x414DU
#define ALBUM_GRID_TOP 68
#define ALBUM_TICK_MS 40U
#define ALBUM_BACKDROP 0x07090DU
#define ALBUM_SURFACE 0x09101CU
#define ALBUM_SURFACE_PRESSED 0x1C2738U
#define ALBUM_INK 0xFFFFFFU
#define ALBUM_DELETE_INK 0xFFA09BU

static const app_ui_palette_t s_album_palette =
{
    .background = ALBUM_BACKDROP,
    .surface = 0x222630,
    .sheet = 0x15191F,
    .pressed = 0x343B47,
    .ink = ALBUM_INK,
    .muted = 0xC6CAD2,
    .accent = 0xD8E5FF,
};

typedef struct album_selection
{
    uint32_t generation;
    uint32_t revision;
    uint32_t position;
} album_selection_t;

typedef struct album_page
{
    album_selection_t selected;
    char capture[sizeof(((album_intent_t *)0)->name)];
    int32_t scroll_y;
    bool detail;
    bool viewing;
    bool foreground;
    bool scanning;
    bool loading;
    bool tracking;
    bool moved;
    bool chrome;
    lv_point_t press;
    int32_t width;
    int32_t height;
    lv_obj_t *root;
    lv_obj_t *viewport;
    lv_obj_t *image;
    lv_obj_t *status;
    lv_obj_t *hint;
    lv_obj_t *heading;
    lv_obj_t *title;
    lv_obj_t *refresh;
    lv_obj_t *trash;
    lv_obj_t *prev;
    lv_obj_t *next;
    lv_obj_t *name;
    lv_obj_t *sheet;
    lv_timer_t *timer;
    lv_image_dsc_t descriptor;
    album_grid_t *grid;
    photo_job_t *scan;
    photo_job_t *load;
    const photo_result_t *index;
    file_service_target_t *target;
    uint32_t session;
    uint32_t operation;
} album_page_t;

_Static_assert(sizeof(album_page_t) <= APP_MANAGER_PAGE_STATE_BYTES, "Album page exceeds arena");
_Static_assert(sizeof(album_intent_t) <= APP_MANAGER_TYPED_BLOB_PAYLOAD_BYTES, "Capture too large");

static bool _album_has_photo(const album_page_t *state)
{
    return state->viewing && state->index != NULL &&
           state->selected.position < state->index->count;
}

static void _album_controls(album_page_t *state)
{
    const bool photo = _album_has_photo(state);
    const bool visible = !photo || state->chrome;
    const bool arrows = photo && visible && state->index->count > 1U;
    lv_obj_set_hidden(state->heading, !visible);
    lv_obj_set_hidden(state->refresh, photo);
    lv_obj_set_hidden(state->trash, !visible || !photo);
    lv_obj_set_hidden(state->prev, !arrows);
    lv_obj_set_hidden(state->next, !arrows);
    lv_obj_set_hidden(state->name, !visible || !photo);
    lv_obj_set_style_bg_opa(state->title, photo ? LV_OPA_80 : LV_OPA_TRANSP, 0);
    if (photo)
    {
        char position[32];
        snprintf(position, sizeof(position), "%lu / %lu",
                 (unsigned long)state->selected.position + 1UL, (unsigned long)state->index->count);
        app_ui_label_set_text_if(state->title, position);
        app_ui_label_set_text_if(state->name, state->index->entries[state->selected.position].name);
    }
    else if (state->index != NULL && state->index->count != 0U)
    {
        char title[40];
        snprintf(title, sizeof(title), "相册  %lu", (unsigned long)state->index->count);
        app_ui_label_set_text_if(state->title, title);
    }
    else
    {
        app_ui_label_set_text_if(state->title, "相册");
    }
}

static void _album_status(album_page_t *state, const char *text)
{
    lv_obj_set_hidden(state->status, text == NULL);
    if (text != NULL)
    {
        app_ui_label_set_text_if(state->status, text);
    }
    lv_obj_set_hidden(state->hint, text == NULL || strcmp(text, "暂无照片") != 0);
}

static void _album_dismiss(album_page_t *state)
{
    if (state->sheet != NULL)
    {
        app_ui_sheet_dismiss(state->sheet);
        state->sheet = NULL;
    }
    free(state->target);
    state->target = NULL;
}

static void _album_release_image(album_page_t *state)
{
    if (state->descriptor.data != NULL)
    {
        lv_obj_set_hidden(state->image, true);
        lv_image_set_src(state->image, NULL);
        lv_image_cache_drop(&state->descriptor);
        memset(&state->descriptor, 0, sizeof(state->descriptor));
    }
    photo_service_release(&state->load);
    state->loading = false;
}

static void _album_clear(album_page_t *state)
{
    _album_dismiss(state);
    _album_release_image(state);
    if (state->grid != NULL)
    {
        state->scroll_y = album_grid_scroll_y(state->grid);
        album_grid_destroy(state->grid);
        state->grid = NULL;
    }
    state->index = NULL;
    photo_service_release(&state->scan);
    state->scanning = false;
    state->tracking = false;
}

static void _album_scan(album_page_t *state)
{
    _album_clear(state);
    uint32_t generation = photo_service_generation();
    uint32_t revision = photo_service_revision();
    if (generation != state->selected.generation || revision != state->selected.revision)
    {
        if (generation != state->selected.generation)
        {
            state->scroll_y = 0;
        }
        state->selected = (album_selection_t)
        {
            .generation = generation, .revision = revision
        };
        state->capture[0] = '\0';
        if (!state->detail)
        {
            state->viewing = false;
        }
    }
    state->chrome = true;
    state->scanning = generation != 0U;
    _album_status(state, state->scanning ? "正在加载" :
                  app_ui_has_internal_storage() ? "请先挂载内置存储" : "请先挂载 SD 卡");
    _album_controls(state);
}

static void _album_open(void *context, uint32_t position)
{
    album_page_t *state = context;
    if (!state->foreground || state->index == NULL || position >= state->index->count)
    {
        return;
    }
    album_selection_t target = state->selected;
    target.position = position;
    app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_ALBUM,
        .page_id = "viewer",
        .has_arguments = true,
        .arguments = {
            .type = ALBUM_INTENT_SELECTION, .version = APP_MANAGER_TYPED_BLOB_VERSION,
            .size = sizeof(target)
        },
        .transition = {.effect = APP_MANAGER_TRANSITION_DEFAULT},
    };
    memcpy(request.arguments.payload, &target, sizeof(target));
    if (app_manager_navigate_async(&request, NULL, NULL) != ESP_OK)
    {
        app_ui_toast_show(state->root, "请重试");
    }
}

static void _album_select(album_page_t *state, uint32_t position)
{
    _album_release_image(state);
    state->selected.position = position;
    state->loading = true;
    _album_status(state, "正在加载");
    _album_controls(state);
}

static void _album_index_ready(album_page_t *state, const photo_result_t *index)
{
    state->index = index;
    if (index->count == 0U)
    {
        _album_status(state, "暂无照片");
        if (state->detail)
        {
            app_ui_request_back();
        }
        return;
    }
    if (state->capture[0] != '\0')
    {
        uint32_t i = 0;
        while (i < index->count && strcmp(index->entries[i].name, state->capture) != 0)
        {
            ++i;
        }
        state->capture[0] = '\0';
        state->viewing = i < index->count;
        state->selected.position = i;
    }
    if (state->viewing)
    {
        _album_select(state, state->selected.position % index->count);
        return;
    }
    _album_controls(state);
    lv_obj_update_layout(state->viewport);
    state->grid = album_grid_create(state->viewport, ALBUM_GRID_TOP, index,
                                    state->scroll_y, _album_open, state);
    _album_status(state, state->grid != NULL ? NULL : "内存不足");
}

static void _album_poll_scan(album_page_t *state)
{
    if (state->scan == NULL)
    {
        esp_err_t err = photo_service_index(&state->scan);
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT)
        {
            state->scanning = false;
            _album_status(state, err == ESP_ERR_NO_MEM ? "内存不足" : "加载失败，请刷新");
        }
        return;
    }
    const photo_result_t *index = photo_service_poll(state->scan);
    if (index == NULL)
    {
        return;
    }
    state->scanning = false;
    if (index->error != ESP_OK || index->generation != state->selected.generation ||
            index->revision != state->selected.revision)
    {
        _album_status(state, index->error == ESP_ERR_NO_MEM ? "内存不足" : "加载失败，请刷新");
        photo_service_release(&state->scan);
        return;
    }
    _album_index_ready(state, index);
}

static void _album_poll_load(album_page_t *state)
{
    if (state->load == NULL)
    {
        esp_err_t err = photo_service_load(&state->load,
                                           state->index->entries[state->selected.position].name,
                                           state->selected.generation, state->selected.revision, state->width, state->height);
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT)
        {
            state->loading = false;
            _album_status(state, err == ESP_ERR_NO_MEM ? "内存不足" : "加载失败");
        }
        return;
    }
    const photo_result_t *result = photo_service_poll(state->load);
    if (result == NULL)
    {
        return;
    }
    state->loading = false;
    if (result->error != ESP_OK)
    {
        _album_status(state, result->error == ESP_ERR_NO_MEM ? "内存不足" : "无法显示图片");
        state->chrome = true;
        _album_controls(state);
        photo_service_release(&state->load);
        return;
    }
    state->descriptor = (lv_image_dsc_t)
    {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = result->width, .h = result->height, .stride = result->width * 2U
                  },
        .data_size = (size_t)result->width * result->height * sizeof(uint16_t),
        .data = (const uint8_t *)result->pixels,
    };
    lv_obj_set_size(state->image, result->width, result->height);
    lv_obj_center(state->image);
    lv_image_set_src(state->image, &state->descriptor);
    lv_obj_set_hidden(state->image, false);
    _album_status(state, NULL);
}

static void _album_poll_delete(album_page_t *state)
{
    file_service_result_t result = {0};
    if (file_service_session_get_result(state->session, &result) != ESP_OK ||
            result.operation_id != state->operation ||
            (result.state != FILE_SERVICE_RESULT_DONE && result.state != FILE_SERVICE_RESULT_FAILED &&
             result.state != FILE_SERVICE_RESULT_CANCELLED))
    {
        return;
    }
    state->operation = 0;
    if (result.state == FILE_SERVICE_RESULT_DONE)
    {
        state->selected.revision = result.revision;
        _album_scan(state);
    }
    else
    {
        app_ui_toast_show(state->root, "删除失败");
    }
}

static void _album_tick(lv_timer_t *timer)
{
    album_page_t *state = lv_timer_get_user_data(timer);
    if (state->operation != 0U)
    {
        _album_poll_delete(state);
        return;
    }
    if (state->selected.generation != photo_service_generation() ||
            state->selected.revision != photo_service_revision())
    {
        if (state->sheet != NULL)
        {
            app_ui_toast_show(state->root, "内容已变化");
        }
        _album_scan(state);
    }
    if (state->scanning)
    {
        _album_poll_scan(state);
    }
    else if (state->loading)
    {
        _album_poll_load(state);
    }
    else if (state->grid != NULL)
    {
        album_grid_tick(state->grid);
    }
}

static void _album_cancel_cb(lv_event_t *event)
{
    _album_dismiss(lv_event_get_user_data(event));
}

static void _album_confirm_cb(lv_event_t *event)
{
    album_page_t *state = lv_event_get_user_data(event);
    if (state->target == NULL || state->operation != 0U)
    {
        return;
    }
    file_service_result_t result = {0};
    esp_err_t err = ESP_OK;
    if (state->session == 0U)
    {
        err = file_service_session_open(&state->session);
    }
    if (err == ESP_OK)
    {
        err = file_service_session_delete(state->session, state->target, &result);
    }
    _album_dismiss(state);
    if (err == ESP_OK)
    {
        state->operation = result.operation_id;
        app_ui_toast_show(state->root, "正在删除");
    }
    else
    {
        app_ui_toast_show(state->root, result.reason == FILE_SERVICE_ERROR_STALE ?
                          "内容已变化" : "删除失败");
    }
}

static void _album_delete_cb(lv_event_t *event)
{
    album_page_t *state = lv_event_get_user_data(event);
    if (!_album_has_photo(state) || state->sheet != NULL || state->operation != 0U)
    {
        return;
    }
    state->target = calloc(1, sizeof(*state->target));
    if (state->target == NULL)
    {
        app_ui_toast_show(state->root, "内存不足");
        return;
    }
    const char *name = state->index->entries[state->selected.position].name;
    if (photo_service_relative_path(name, state->target->relative_path,
                                    sizeof(state->target->relative_path)) != ESP_OK)
    {
        _album_dismiss(state);
        app_ui_toast_show(state->root, "删除失败");
        return;
    }
    state->target->generation = state->selected.generation;
    state->target->revision = state->selected.revision;
    state->sheet = app_ui_sheet_open(state->root, "删除照片", name);
    if (state->sheet == NULL ||
            app_ui_sheet_add_message(state->sheet, "此操作无法撤销") == NULL ||
            app_ui_sheet_add_action(state->sheet, "删除", true, _album_confirm_cb, state) == NULL ||
            app_ui_sheet_add_action(state->sheet, "取消", false, _album_cancel_cb, state) == NULL)
    {
        _album_dismiss(state);
    }
}

static void _album_move(album_page_t *state, bool next)
{
    if (!_album_has_photo(state) || state->sheet != NULL || state->operation != 0U ||
            state->index->count < 2U)
    {
        return;
    }
    const uint32_t count = state->index->count;
    _album_select(state, (state->selected.position + (next ? 1U : count - 1U)) % count);
}

static void _album_arrow_cb(lv_event_t *event)
{
    album_page_t *state = lv_event_get_user_data(event);
    _album_move(state, lv_event_get_current_target(event) == state->next);
}

static void _album_input_cb(lv_event_t *event)
{
    album_page_t *state = lv_event_get_user_data(event);
    if (!_album_has_photo(state) || state->sheet != NULL || state->operation != 0U)
    {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET)
    {
        state->tracking = false;
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED)
    {
        return;
    }
    lv_indev_t *indev = lv_event_get_indev(event);
    if (indev == NULL)
    {
        return;
    }
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    if (code == LV_EVENT_PRESSED)
    {
        state->press = point;
        state->tracking = true;
        state->moved = false;
        return;
    }
    if (!state->tracking)
    {
        return;
    }
    int32_t dx = point.x - state->press.x;
    int32_t dy = point.y - state->press.y;
    if (abs(dx) > 10 || abs(dy) > 10)
    {
        state->moved = true;
    }
    if (code == LV_EVENT_RELEASED)
    {
        state->tracking = false;
        if (!state->moved)
        {
            state->chrome = !state->chrome;
            _album_controls(state);
        }
        else if (state->press.x >= 32 && state->press.x < state->width - 32 &&
                 state->press.y >= 52 && abs(dx) >= 48 && abs(dx) > abs(dy) * 2)
        {
            _album_move(state, dx < 0);
        }
    }
}

static void _album_refresh_cb(lv_event_t *event)
{
    album_page_t *state = lv_event_get_user_data(event);
    if (state->operation == 0U)
    {
        _album_scan(state);
    }
}

static lv_obj_t *_album_label(lv_obj_t *root, int32_t width, app_theme_font_id_t font,
                              bool pill)
{
    lv_obj_t *label = lv_label_create(root);
    lv_obj_remove_style_all(label);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, app_ui_font(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(ALBUM_INK), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, "");
    if (pill)
    {
        if (width != LV_SIZE_CONTENT)
        {
            lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        }
        lv_obj_set_height(label, APP_UI_CHIP_HEIGHT);
        lv_obj_set_style_bg_color(label, lv_color_hex(ALBUM_SURFACE), 0);
        lv_obj_set_style_bg_opa(label, LV_OPA_80, 0);
        lv_obj_set_style_radius(label, 12, 0);
        lv_obj_set_style_pad_hor(label, 8, 0);
        lv_obj_set_style_pad_ver(label, (APP_UI_CHIP_HEIGHT -
                                         lv_font_get_line_height(app_ui_font(font))) / 2, 0);
    }
    app_ui_make_passive(label, false);
    return label;
}

static void _album_button_style(lv_obj_t *button, uint32_t ink)
{
    lv_obj_set_style_bg_color(button, lv_color_hex(ALBUM_SURFACE), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_80, 0);
    lv_obj_set_style_radius(button, 12, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(ALBUM_SURFACE_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    app_ui_icon_button_set_color(button, ink);
}

static void _album_mount(const app_manager_page_context_t *context)
{
    album_page_t *state = context->state;
    lv_obj_t *root = app_ui_root_create(context->screen, ALBUM_BACKDROP);
    app_ui_palette_bind(root, &s_album_palette);
    state->root = root;
    lv_obj_set_clickable(root, true);
    lv_obj_add_event_cb(root, _album_input_cb, LV_EVENT_ALL, state);
    lv_obj_update_layout(root);
    state->width = lv_obj_get_width(root);
    state->height = lv_obj_get_height(root);

    const int32_t safe_left = app_ui_safe_edge(APP_UI_SAFE_LEFT, 16);
    const int32_t safe_right = app_ui_safe_edge(APP_UI_SAFE_RIGHT, 16);
    const int32_t safe_top = app_ui_safe_edge(APP_UI_SAFE_TOP, 0);
    const int32_t safe_bottom = app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 16);
    state->image = lv_image_create(root);
    app_ui_make_passive(state->image, false);
    lv_obj_set_hidden(state->image, true);
    state->status = _album_label(root, state->width - safe_left - safe_right,
                                 APP_THEME_FONT_BODY, false);
    lv_obj_align(state->status, LV_ALIGN_CENTER, 0, -12);
    state->hint = _album_label(root, state->width - safe_left - safe_right,
                               APP_THEME_FONT_SMALL, false);
    lv_label_set_text(state->hint, app_ui_has_internal_storage() ?
                      "内置存储 / " PHOTO_DIRECTORY : "SD / " PHOTO_DIRECTORY);
    lv_obj_set_style_text_color(state->hint, lv_color_hex(s_album_palette.muted), 0);
    lv_obj_align(state->hint, LV_ALIGN_CENTER, 0, 24);

    state->viewport = lv_obj_create(root);
    lv_obj_remove_style_all(state->viewport);
    const int32_t grid_left = app_ui_safe_edge(APP_UI_SAFE_LEFT, 8);
    lv_obj_set_pos(state->viewport, grid_left, safe_top);
    lv_obj_set_size(state->viewport, state->width - grid_left - app_ui_safe_edge(APP_UI_SAFE_RIGHT, 8),
                    state->height - safe_top - app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 0));
    lv_obj_set_scrollbar_mode(state->viewport, LV_SCROLLBAR_MODE_OFF);
    app_ui_make_passive(state->viewport, false);
    state->heading = app_ui_button_row_create(state->viewport, ALBUM_GRID_TOP);
    lv_obj_set_style_pad_hor(state->heading, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *back = app_ui_back_create(state->heading, ALBUM_INK);
    _album_button_style(back, ALBUM_INK);
    state->title = _album_label(state->heading, LV_SIZE_CONTENT, APP_THEME_FONT_HEAD, true);
    state->refresh = app_ui_icon_button_create(state->heading, APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH,
        APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _album_refresh_cb, state);
    _album_button_style(state->refresh, ALBUM_INK);
    state->trash = app_ui_icon_button_create(state->heading, APP_IMAGE_UI_TRASH, LV_SYMBOL_TRASH,
        APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _album_delete_cb, state);
    _album_button_style(state->trash, ALBUM_DELETE_INK);
    state->prev = app_ui_icon_button_create(root, APP_IMAGE_UI_CHEVRON_LEFT, LV_SYMBOL_LEFT,
                                            APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _album_arrow_cb, state);
    _album_button_style(state->prev, ALBUM_INK);
    lv_obj_align(state->prev, LV_ALIGN_BOTTOM_LEFT, safe_left, -safe_bottom);
    state->next = app_ui_icon_button_create(root, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT,
                                            APP_UI_CHIP_HEIGHT, APP_UI_BUTTON_SECONDARY, _album_arrow_cb, state);
    _album_button_style(state->next, ALBUM_INK);
    lv_obj_align(state->next, LV_ALIGN_BOTTOM_RIGHT, -safe_right, -safe_bottom);
    state->name = _album_label(root, state->width - safe_left - safe_right -
                               2 * (APP_UI_CHIP_HEIGHT + 8), APP_THEME_FONT_SMALL, true);
    lv_obj_align(state->name, LV_ALIGN_BOTTOM_MID, 0, -safe_bottom);
    _album_controls(state);
    _album_status(state, "正在加载");
    state->timer = app_ui_timer_create_passive(_album_tick, ALBUM_TICK_MS, state);
}

static void _album_intent(const app_manager_page_context_t *context)
{
    album_page_t *state = context->state;
    const app_manager_typed_blob_t *args = context->arguments;
    state->detail = context->route_user_data != NULL;
    state->viewing = state->detail;
    state->capture[0] = '\0';
    state->scroll_y = 0;
    state->selected = (album_selection_t)
    {
        0
    };
    if (args != NULL && args->version == APP_MANAGER_TYPED_BLOB_VERSION)
    {
        if (state->detail && args->type == ALBUM_INTENT_SELECTION &&
                args->size == sizeof(state->selected))
        {
            memcpy(&state->selected, args->payload, sizeof(state->selected));
        }
        else if (!state->detail && args->type == ALBUM_INTENT_CAPTURE &&
                 args->size == sizeof(album_intent_t))
        {
            album_intent_t target;
            memcpy(&target, args->payload, sizeof(target));
            if (target.name[0] != '\0' && memchr(target.name, '\0', sizeof(target.name)) != NULL)
            {
                memcpy(state->capture, target.name, sizeof(target.name));
                state->selected.generation = target.generation;
                state->selected.revision = target.revision;
                state->viewing = true;
            }
        }
    }
    if (state->foreground)
    {
        _album_scan(state);
    }
}

static void _album_resume(const app_manager_page_context_t *context)
{
    album_page_t *state = context->state;
    state->foreground = true;
    app_manager_pm_hold_display(APP_MANAGER_PM_HOLD_UNTIL_RELEASE);
    _album_scan(state);
    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
        lv_timer_ready(state->timer);
    }
    else
    {
        _album_status(state, "内存不足");
    }
}

static esp_err_t _album_pause(const app_manager_page_context_t *context)
{
    album_page_t *state = context->state;
    state->foreground = false;
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    _album_clear(state);
    app_manager_pm_hold_display(0U);
    if (state->session != 0U)
    {
        esp_err_t err = file_service_session_close(state->session);
        if (err != ESP_OK)
        {
            return err;
        }
        state->session = 0;
        state->operation = 0;
    }
    return ESP_OK;
}

static void _album_unmount(const app_manager_page_context_t *context)
{
    album_page_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    _album_clear(state);
    lv_obj_delete(state->root);
    state->root = NULL;
}

static const app_manager_page_ops_t s_album_ops =
{
    .start = _album_intent,
    .new_intent = _album_intent,
    .mount = _album_mount,
    .resume = _album_resume,
    .pause = _album_pause,
    .unmount = _album_unmount,
};

static const app_manager_page_definition_t s_album_definition =
{
    .ops = &s_album_ops,
    .memory_size = sizeof(album_page_t),
};

static char s_viewer_route;

static const app_manager_page_route_t s_album_routes[] =
{
    {.page_id = "main", .definition = &s_album_definition},
    {.page_id = "viewer", .definition = &s_album_definition, .user_data = &s_viewer_route},
};

APP_MANAGER_APP_EXPORT_META(album, APP_IMAGE_ALBUM_ICON, "相册",
                            APP_MANAGER_ID_ALBUM, "main",
                            APP_MANAGER_APP_FLAG_NONE, s_album_routes, 46U,
                            "浏览已保存的照片");
