#include "home_styles_page.h"
#include "album_grid.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "chore_service.h"
#include "home_artwork.h"
#include "home_face.h"
#include "photo_service.h"
#include "time_service.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOME_CARD_SHRINK   40
#define HOME_CARD_GAP      20
#define HOME_CARD_SLOP     6
#define HOME_CARD_SNAP_MS  160
#define HOME_GRID_TOP      130
#define HOME_POLL_MS       50

/* Carousel positions are independent of the saved style IDs. */
static const home_style_t s_card_order[HOME_STYLE_COUNT] =
{
    HOME_STYLE_AQUARIUM, HOME_STYLE_TODAY, HOME_STYLE_PHOTO
};

typedef struct home_style_card
{
    lv_obj_t *root;
    lv_obj_t *clock;
    lv_obj_t *date;
    int32_t offset;
} home_style_card_t;

typedef struct home_gallery
{
    lv_obj_t *panel;
    lv_obj_t *viewport;
    lv_obj_t *status;
    album_grid_t *grid;
    photo_job_t *scan;
    photo_job_t *load;
    uint32_t generation;
    uint32_t revision;
    uint32_t choice;
    bool scanned;
} home_gallery_t;

typedef struct home_styles_page
{
    home_style_session_t *session;
    home_style_prefs_t draft;
    home_style_prefs_t selection;
    bool editing;
    bool browsing;
    int32_t scroll_y;

    lv_obj_t *root;
    home_style_card_t cards[HOME_STYLE_COUNT];
    lv_obj_t *title;
    lv_obj_t *choose;
    lv_obj_t *apply;
    int32_t width;
    int32_t height;
    int32_t card_height;
    int32_t stride;
    int32_t offset;
    int32_t press_offset;
    lv_point_t press;
    bool tracking;
    bool moved;
    lv_timer_t *timer;
    home_dial_t today;
    home_aquarium_t tank;
    home_photo_t photo;
    home_gallery_t gallery;

    chore_service_handle_t save;
    atomic_bool done;
    esp_err_t result;
    lv_obj_t *save_barrier;
} home_styles_page_t;

_Static_assert(sizeof(home_styles_page_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Home styles exceed the page arena");
_Static_assert(HOME_WALLPAPER_BYTES == PHOTO_NAME_BYTES, "Home must retain complete photo names");

static lv_obj_t *_home_styles_label(lv_obj_t *parent, const char *text, app_theme_font_id_t font)
{
    lv_obj_t *label = lv_label_create(parent);
    app_ui_make_passive(label, false);
    lv_obj_set_style_text_font(label, app_ui_font(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *_home_styles_readout(lv_obj_t *card, app_theme_font_id_t font)
{
    /* Keep each readout on one line as the card shrinks and slides off screen. */
    lv_obj_t *label = _home_styles_label(card, "", font);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    return label;
}

static bool _home_styles_current(const home_styles_page_t *page)
{
    const home_style_prefs_t *active = &page->session->prefs;
    return page->session->loaded && active->style == page->draft.style &&
           (page->draft.style != HOME_STYLE_PHOTO ||
            strcmp(active->wallpaper, page->draft.wallpaper) == 0);
}

static void _home_styles_cache_photo(home_styles_page_t *page)
{
    home_style_session_t *session = page->session;
    if (session->prefs.style == HOME_STYLE_PHOTO &&
            strcmp(session->prefs.wallpaper, page->draft.wallpaper) == 0)
    {
        home_photo_cache(&page->photo, &session->wallpaper);
    }
}

static void _home_styles_clock(home_styles_page_t *page)
{
    struct tm local;
    const bool valid = time_service_get_local(&local) == ESP_OK;
    const int hour = valid ? local.tm_hour : -1;
    char time[6] = "--:--";
    char date[32] = "日期未知";
    if (valid)
    {
        strftime(time, sizeof(time), "%H:%M", &local);
        snprintf(date, sizeof(date), "%d月%d日", local.tm_mon + 1, local.tm_mday);
    }
    for (int i = 0; i < HOME_STYLE_COUNT; ++i)
    {
        app_ui_label_set_text_if(page->cards[i].clock, time);
        app_ui_label_set_text_if(page->cards[i].date, date);
    }
    home_aquarium_clock(&page->tank, time, hour);
    home_dial_set_hour(&page->today, hour);
    lv_arc_set_angles(page->today.ring, 0, valid ? local.tm_sec * 6 : 0);
}

static home_style_t _home_styles_nearest(const home_styles_page_t *page, int offset)
{
    return s_card_order[(offset + page->stride / 2) / page->stride];
}

static void _home_styles_show(home_styles_page_t *page)
{
    static const char *const names[] =
    {
        [HOME_STYLE_AQUARIUM] = "像素鱼缸",
        [HOME_STYLE_TODAY] = "今日概览",
        [HOME_STYLE_PHOTO] = "照片时钟",
    };
    const home_style_t focus = page->draft.style;
    app_ui_label_set_text_if(page->title, names[focus]);
    lv_obj_set_hidden(page->choose, focus != HOME_STYLE_PHOTO);
    const bool current = _home_styles_current(page);
    app_ui_button_set_text(page->apply, current ? "使用中" : "使用");
    app_ui_button_set_kind(page->apply, current ? APP_UI_BUTTON_SECONDARY : APP_UI_BUTTON_PRIMARY);
}

static void _home_styles_focus(home_styles_page_t *page, home_style_t focus)
{
    if (page->draft.style == focus)
    {
        return;
    }
    page->draft.style = focus;
    _home_styles_show(page);
    if (page->timer != NULL)
    {
        lv_timer_ready(page->timer);
    }
}

/* Keep the pitch fixed while resizing the cards so their centers track the
 * pointer. A settling animation only draws, never changes the chosen face. */
static void _home_styles_slide(void *context, int32_t offset)
{
    home_styles_page_t *page = context;
    page->offset = offset;
    const int stride = page->stride;
    for (int i = 0; i < HOME_STYLE_COUNT; ++i)
    {
        lv_obj_t *card = page->cards[i].root;
        const int x = page->cards[i].offset - offset;
        const int distance = abs(x) < stride ? abs(x) : stride;
        const int shrink = HOME_CARD_SHRINK * distance / stride;
        const int h = page->card_height - shrink;
        lv_obj_set_size(card, h * page->width / page->height, h);
        lv_obj_align(card, LV_ALIGN_TOP_MID, x, HOME_CARD_TOP + shrink / 2);
        lv_obj_set_style_opa(card, LV_OPA_COVER - (LV_OPA_COVER - LV_OPA_60) * distance / stride, 0);
        lv_obj_set_style_outline_opa(card, LV_OPA_COVER * (stride - distance) / stride, 0);
    }
}

static void _home_styles_snap(home_styles_page_t *page)
{
    const int target = page->cards[page->draft.style].offset;
    if (page->offset == target)
    {
        (void)lv_anim_delete(page, _home_styles_slide);
        return;
    }
    lv_anim_t slide;
    lv_anim_init(&slide);
    lv_anim_set_var(&slide, page);
    lv_anim_set_exec_cb(&slide, _home_styles_slide);
    lv_anim_set_values(&slide, page->offset, target);
    lv_anim_set_duration(&slide, HOME_CARD_SNAP_MS);
    lv_anim_set_path_cb(&slide, lv_anim_path_ease_out);
    if (lv_anim_start(&slide) == NULL)
    {
        _home_styles_slide(page, target);
    }
}

static void _home_styles_drag(lv_event_t *event)
{
    home_styles_page_t *page = lv_event_get_user_data(event);
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET || code == LV_EVENT_CANCEL)
    {
        if (page->tracking)
        {
            page->tracking = false;
            _home_styles_snap(page);
        }
        return;
    }
    if (page->browsing || page->save_barrier != NULL ||
            (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED))
    {
        return;
    }
    lv_indev_t *input = lv_event_get_indev(event);
    if (input == NULL)
    {
        return;
    }
    lv_point_t point;
    lv_indev_get_point(input, &point);
    if (code == LV_EVENT_PRESSED)
    {
        (void)lv_anim_delete(page, _home_styles_slide);
        page->press = point;
        page->press_offset = page->offset;
        page->tracking = true;
        page->moved = false;
        return;
    }
    if (!page->tracking)
    {
        return;
    }
    const int dx = point.x - page->press.x;
    const int dy = point.y - page->press.y;
    if (abs(dx) > HOME_CARD_SLOP || abs(dy) > HOME_CARD_SLOP)
    {
        page->moved = true;
    }
    if (page->moved && (abs(dx) >= abs(dy) || page->offset != page->press_offset))
    {
        const int last = (HOME_STYLE_COUNT - 1) * page->stride;
        const int offset = page->press_offset - dx;
        const int bounded = offset < 0 ? 0 : offset > last ? last : offset;
        if (bounded != page->offset)
        {
            _home_styles_focus(page, _home_styles_nearest(page, bounded));
            _home_styles_slide(page, bounded);
        }
    }
    if (code == LV_EVENT_RELEASED)
    {
        page->tracking = false;
        _home_styles_snap(page);
    }
}

static void _home_gallery_clear(home_gallery_t *gallery)
{
    if (gallery->grid != NULL)
    {
        album_grid_destroy(gallery->grid);
        gallery->grid = NULL;
    }
    photo_service_release(&gallery->load);
    photo_service_release(&gallery->scan);
    gallery->choice = 0;
    gallery->scanned = false;
}

static void _home_gallery_close(home_styles_page_t *page)
{
    _home_gallery_clear(&page->gallery);
    lv_obj_delete(page->gallery.panel);
    page->gallery = (home_gallery_t)
    {
        0
    };
    page->browsing = false;
    page->scroll_y = 0;
    _home_styles_clock(page);
    _home_styles_show(page);
}

static void _home_gallery_cancel(lv_event_t *event)
{
    _home_gallery_close(lv_event_get_user_data(event));
}

static void _home_gallery_default(lv_event_t *event)
{
    home_styles_page_t *page = lv_event_get_user_data(event);
    page->draft.wallpaper[0] = '\0';
    home_photo_select(&page->photo, NULL);
    _home_gallery_close(page);
}

static void _home_gallery_pick(void *context, uint32_t index)
{
    home_gallery_t *gallery = context;
    if (gallery->choice == 0)
    {
        gallery->choice = index + 1;
    }
}

static void _home_gallery_load(home_styles_page_t *page)
{
    home_gallery_t *gallery = &page->gallery;
    if (gallery->load == NULL)
    {
        const photo_result_t *index = photo_service_poll(gallery->scan);
        const char *name = index->entries[gallery->choice - 1U].name;
        esp_err_t err = photo_service_load_exact(&gallery->load, name, index->generation,
            index->revision, page->width, page->height);
        if (err == ESP_ERR_TIMEOUT || err == ESP_OK)
        {
            return;
        }
        gallery->choice = 0;
        app_ui_toast_show(gallery->panel, "无法读取图片");
        return;
    }
    const photo_result_t *result = photo_service_poll(gallery->load);
    if (result == NULL)
    {
        return;
    }
    if (result->error == ESP_OK)
    {
        memcpy(page->draft.wallpaper, result->name, sizeof(page->draft.wallpaper));
        home_photo_select(&page->photo, gallery->load);
        gallery->load = NULL;
        _home_styles_cache_photo(page);
        _home_gallery_close(page);
        return;
    }

    if (result->error == ESP_ERR_INVALID_SIZE && result->width && result->height)
    {
        char message[96];
        snprintf(message, sizeof(message), "图片 %u×%u\n需要 %d×%d", (unsigned)result->width,
                 (unsigned)result->height, (int)page->width, (int)page->height);
        app_ui_toast_show(gallery->panel, message);
    }
    else
    {
        app_ui_toast_show(gallery->panel, "无法读取图片");
    }
    photo_service_release(&gallery->load);
    gallery->choice = 0;
}

static void _home_gallery_tick(home_styles_page_t *page)
{
    home_gallery_t *gallery = &page->gallery;
    const uint32_t generation = photo_service_generation();
    const uint32_t revision = photo_service_revision();
    if (generation != gallery->generation || revision != gallery->revision)
    {
        _home_gallery_clear(gallery);
        gallery->generation = generation;
        gallery->revision = revision;
        app_ui_label_set_text_if(gallery->status, "读取中");
    }
    if (gallery->choice)
    {
        _home_gallery_load(page);
        return;
    }
    if (gallery->scanned)
    {
        album_grid_tick(gallery->grid);
        return;
    }
    if (generation == 0)
    {
        app_ui_label_set_text_if(gallery->status, app_ui_has_internal_storage() ? "内置存储未挂载" : "未挂载存储卡");
        return;
    }
    if (gallery->scan == NULL)
    {
        const esp_err_t err = photo_service_index(&gallery->scan);
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT)
        {
            gallery->scanned = true;
            app_ui_label_set_text_if(gallery->status, app_ui_has_internal_storage() ? "无法读取内置存储" : "无法读取存储卡");
        }
        return;
    }
    const photo_result_t *index = photo_service_poll(gallery->scan);
    if (index == NULL)
    {
        return;
    }
    gallery->scanned = true;
    if (index->error != ESP_OK || index->count == 0)
    {
        const bool internal = app_ui_has_internal_storage();
        const char *empty = internal ? "请将图片放入内置存储\n" PHOTO_DIRECTORY " 目录" :
                            "请将图片放入存储卡\n" PHOTO_DIRECTORY " 目录";
        const char *failed = internal ? "无法读取内置存储" : "无法读取存储卡";
        app_ui_label_set_text_if(gallery->status, index->error == ESP_OK ? empty : failed);
        return;
    }
    lv_obj_update_layout(gallery->viewport);
    gallery->grid = album_grid_create(gallery->viewport, 0, index, page->scroll_y,
                                      _home_gallery_pick, gallery);
    app_ui_label_set_text_if(gallery->status, gallery->grid != NULL ? "" : "无法显示缩略图");
}

static void _home_gallery_open(home_styles_page_t *page)
{
    home_gallery_t *gallery = &page->gallery;
    gallery->panel = app_ui_modal_create(page->root);
    page->browsing = gallery->panel != NULL;
    if (!page->browsing)
    {
        return;
    }
    lv_obj_set_style_bg_color(gallery->panel, lv_color_hex(APP_UI_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(gallery->panel, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(gallery->panel, 12, 0);
    app_ui_apply_safe_padding(gallery->panel, true, false, true);
    lv_obj_t *close = app_ui_icon_button_create(gallery->panel, APP_IMAGE_UI_CLOSE,
        LV_SYMBOL_CLOSE, 52, APP_UI_BUTTON_SECONDARY, _home_gallery_cancel, page);
    lv_obj_align(close, LV_ALIGN_TOP_LEFT, 0, app_ui_safe_edge(APP_UI_SAFE_TOP, 6));
    lv_obj_t *title = _home_styles_label(gallery->panel, "选择壁纸", APP_THEME_FONT_HEAD);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, app_ui_safe_edge(APP_UI_SAFE_TOP, 12));

    char hint[48];
    snprintf(hint, sizeof(hint), PHOTO_DIRECTORY "  %d×%d", (int)page->width, (int)page->height);
    lv_obj_t *caption = _home_styles_label(gallery->panel, hint, APP_THEME_FONT_SMALL);
    lv_obj_set_style_text_color(caption, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_obj_align(caption, LV_ALIGN_TOP_LEFT, 4, 80);
    lv_obj_t *row = app_ui_button_row_create(gallery->panel, 52);
    lv_obj_set_width(row, 124);
    lv_obj_align(row, LV_ALIGN_TOP_RIGHT, 0, 66);
    app_ui_button_create(row, "默认壁纸", _home_gallery_default, page);

    gallery->viewport = lv_obj_create(gallery->panel);
    lv_obj_remove_style_all(gallery->viewport);
    app_ui_make_passive(gallery->viewport, false);
    lv_obj_set_size(gallery->viewport, LV_PCT(100),
                    page->height - HOME_GRID_TOP - lv_obj_get_style_pad_bottom(gallery->panel, 0));
    lv_obj_align(gallery->viewport, LV_ALIGN_BOTTOM_MID, 0, 0);
    gallery->status = _home_styles_label(gallery->viewport, "读取中", APP_THEME_FONT_BODY);
    lv_obj_set_style_text_align(gallery->status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(gallery->status);
}

/* A fallback face is safe to show, but cannot supply a saved filename. */
static bool _home_styles_ready(home_styles_page_t *page)
{
    if (page->editing && page->session->loaded)
    {
        return true;
    }
    if (!page->editing)
    {
        page->editing = home_style_try_edit();
        if (!page->editing)
        {
            app_ui_toast_show(page->root, "正在更新壁纸，请稍后重试");
            return false;
        }
    }
    if (!home_style_session_get()->loaded)
    {
        app_ui_toast_show(page->root, "读取设置失败，请重试");
        return false;
    }
    memcpy(page->draft.wallpaper, page->session->prefs.wallpaper, sizeof(page->draft.wallpaper));
    home_photo_select(&page->photo, photo_service_retain(page->session->wallpaper));
    _home_styles_show(page);
    return true;
}

static void _home_styles_choose(lv_event_t *event)
{
    home_styles_page_t *page = lv_event_get_user_data(event);
    if (page->save_barrier == NULL && page->timer != NULL && _home_styles_ready(page))
    {
        _home_gallery_open(page);
        lv_timer_set_period(page->timer, HOME_POLL_MS);
        lv_timer_ready(page->timer);
    }
}

static void _home_styles_finish_save(home_styles_page_t *page)
{
    lv_obj_delete(page->save_barrier);
    page->save_barrier = NULL;
    if (page->result != ESP_OK)
    {
        app_ui_button_set_text(page->apply, "使用");
        app_ui_toast_show(page->root, "保存失败，请重试");
        return;
    }
    home_style_session_t *session = page->session;
    session->prefs = page->selection;
    if (page->selection.style == HOME_STYLE_PHOTO)
    {
        home_photo_cache(&page->photo, &session->wallpaper);
    }
    else
    {
        photo_service_release(&session->wallpaper);
    }
    _home_styles_show(page);
}

/* The worker reads only the frozen selection. The UI publishes it on success. */
static void _home_styles_write(const chore_service_cancel_token_t *cancel, void *argument)
{
    home_styles_page_t *page = argument;
    if (!chore_service_cancel_pending(cancel))
    {
        page->result = home_style_save(&page->selection);
    }
}

static void _home_styles_write_done(void *argument)
{
    home_styles_page_t *page = argument;
    atomic_store_explicit(&page->done, true, memory_order_release);
}

static void _home_styles_apply(lv_event_t *event)
{
    home_styles_page_t *page = lv_event_get_user_data(event);
    if (page->save_barrier != NULL || page->timer == NULL || !_home_styles_ready(page))
    {
        return;
    }
    if (_home_styles_current(page))
    {
        app_ui_request_back();
        return;
    }
    page->save_barrier = app_ui_modal_create(page->root);
    if (page->save_barrier == NULL)
    {
        app_ui_toast_show(page->root, "内存不足");
        return;
    }
    /* Only applying the photo face commits a previewed wallpaper. */
    page->selection = page->draft.style == HOME_STYLE_PHOTO ? page->draft : page->session->prefs;
    page->selection.style = page->draft.style;
    const chore_service_job_t job =
    {
        .run = _home_styles_write, .release = _home_styles_write_done, .arg = page,
    };
    page->result = ESP_FAIL;
    atomic_store_explicit(&page->done, false, memory_order_relaxed);
    if (chore_service_submit(&job, &page->save) != ESP_OK)
    {
        _home_styles_finish_save(page);
        return;
    }
    app_ui_button_set_text(page->apply, "保存中");
    lv_timer_set_period(page->timer, HOME_POLL_MS);
    lv_timer_ready(page->timer);
}

static void _home_styles_tap(lv_event_t *event)
{
    home_styles_page_t *page = lv_event_get_user_data(event);
    /* A non-scrolling LVGL object can still send SHORT_CLICKED after a drag. */
    if (page->moved || page->browsing || page->save_barrier != NULL)
    {
        return;
    }
    /* One viewport owns the gesture, including the gaps and clipped cards. */
    for (int i = 0; i < HOME_STYLE_COUNT; ++i)
    {
        lv_area_t bounds;
        lv_obj_get_coords(page->cards[i].root, &bounds);
        if (page->press.x < bounds.x1 || page->press.x > bounds.x2 ||
                page->press.y < bounds.y1 || page->press.y > bounds.y2)
        {
            continue;
        }
        const home_style_t style = (home_style_t)i;
        if (page->draft.style == style && style == _home_styles_nearest(page, page->offset))
        {
            _home_styles_apply(event);
        }
        else
        {
            _home_styles_focus(page, style);
            _home_styles_snap(page);
        }
        return;
    }
}

static void _home_styles_tick(lv_timer_t *timer)
{
    home_styles_page_t *page = lv_timer_get_user_data(timer);
    if (page->save_barrier != NULL)
    {
        if (atomic_load_explicit(&page->done, memory_order_acquire))
        {
            _home_styles_finish_save(page);
            if (page->result == ESP_OK)
            {
                app_ui_request_back();
            }
        }
        return;
    }
    if (page->browsing)
    {
        _home_gallery_tick(page);
        return;
    }
    _home_styles_clock(page);
    const bool loading = page->draft.style != HOME_STYLE_AQUARIUM &&
                         home_photo_refresh(&page->photo, page->draft.wallpaper);
    _home_styles_cache_photo(page);
    lv_timer_set_period(timer, loading ? HOME_POLL_MS : 1000);
}

static void _home_styles_today(home_dial_t *dial, lv_obj_t *card, int size)
{
    dial->horizon = lv_image_create(card);
    app_ui_make_passive(dial->horizon, false);
    dial->preview = true;
    lv_obj_align(dial->horizon, LV_ALIGN_TOP_MID, 0, 0);
    dial->ring = app_ui_ring_create(card, size, 4, 0x373B64);
    lv_obj_center(dial->ring);
    lv_obj_t *ticks = app_ui_round_ticks_create(dial->ring, 60, 5);
    dial->ticks = ticks;
    lv_obj_set_style_pad_all(ticks, 6, 0);
    lv_obj_set_style_length(ticks, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_width(ticks, 1, LV_PART_ITEMS);
    lv_obj_set_style_line_color(ticks, lv_color_hex(0x6685A1), LV_PART_ITEMS);
    lv_obj_set_style_length(ticks, 4, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_INDICATOR);
}

static void _home_styles_cards(home_styles_page_t *page)
{
    const int width = page->card_height * page->width / page->height;
    const int side = (page->card_height - HOME_CARD_SHRINK) * page->width / page->height;
    page->stride = (width + side) / 2 + HOME_CARD_GAP;
    for (int i = 0; i < HOME_STYLE_COUNT; ++i)
    {
        lv_obj_t *card = lv_obj_create(page->root);
        home_style_card_t *preview = &page->cards[s_card_order[i]];
        preview->root = card;
        preview->offset = i * page->stride;
        lv_obj_remove_style_all(card);
        app_ui_make_passive(card, false);
        lv_obj_set_style_radius(card, 15, 0);
        lv_obj_set_style_clip_corner(card, true, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x0B1429), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_outline_color(card, lv_color_hex(APP_UI_COLOR_RAIN), 0);
        lv_obj_set_style_outline_pad(card, 3, 0);
        lv_obj_set_style_outline_width(card, 3, 0);
    }
    home_style_card_t *tank = &page->cards[HOME_STYLE_AQUARIUM];
    if (!home_aquarium_create(&page->tank, tank->root, true))
    {
        tank->clock = _home_styles_readout(tank->root, APP_THEME_FONT_HEAD);
        lv_obj_center(tank->clock);
    }
    tank->date = _home_styles_readout(tank->root, APP_THEME_FONT_SMALL);
    lv_obj_align(tank->date, LV_ALIGN_TOP_MID, 0, LV_PCT(26));

    home_style_card_t *today = &page->cards[HOME_STYLE_TODAY];
    _home_styles_today(&page->today, today->root, width * 7 / 10);
    today->clock = _home_styles_readout(today->root, APP_THEME_FONT_HEAD);
    lv_obj_center(today->clock);
    today->date = _home_styles_readout(today->root, APP_THEME_FONT_SMALL);
    lv_obj_align(today->date, LV_ALIGN_BOTTOM_MID, 0, -10);

    home_style_card_t *photo = &page->cards[HOME_STYLE_PHOTO];
    home_photo_create(&page->photo, photo->root, true);
    photo->clock = _home_styles_readout(photo->root, APP_THEME_FONT_HEAD);
    lv_obj_align(photo->clock, LV_ALIGN_TOP_LEFT, 14, 11);
    photo->date = _home_styles_readout(photo->root, APP_THEME_FONT_SMALL);
    lv_obj_align(photo->date, LV_ALIGN_TOP_LEFT, 14, 50);
    _home_styles_clock(page);
}

static void _home_styles_start(const app_manager_page_context_t *context)
{
    home_styles_page_t *page = context->state;
    page->editing = home_style_try_edit();
    page->session = home_style_session_get();
    page->draft = page->session->prefs;
    page->photo.current = photo_service_retain(page->session->wallpaper);
    atomic_init(&page->done, false);
}

static void _home_styles_mount(const app_manager_page_context_t *context)
{
    home_styles_page_t *page = context->state;
    lv_display_t *display = lv_obj_get_display(context->screen);
    page->width = lv_display_get_horizontal_resolution(display);
    page->height = lv_display_get_vertical_resolution(display);
    page->card_height = page->height - HOME_CARD_TOP - HOME_CARD_FOOTER;
    page->root = app_ui_root_create(context->screen, APP_UI_COLOR_BACKGROUND);
    lv_obj_set_clickable(page->root, true);
    lv_obj_set_press_lock(page->root, true);
    lv_obj_add_event_cb(page->root, _home_styles_drag, LV_EVENT_ALL, page);
    lv_obj_add_event_cb(page->root, _home_styles_tap, LV_EVENT_SHORT_CLICKED, page);
    const int32_t safe_left = app_ui_safe_edge(APP_UI_SAFE_LEFT, 4);
    const int32_t safe_top = app_ui_safe_edge(APP_UI_SAFE_TOP, 6);
    const int32_t safe_bottom = app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 18);
    lv_obj_t *back = app_ui_back_create(page->root, APP_UI_COLOR_TEXT);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, safe_left, safe_top);
    lv_obj_t *heading = _home_styles_label(page->root, "主页风格", APP_THEME_FONT_HEAD);
    lv_obj_align(heading, LV_ALIGN_TOP_MID, 0, app_ui_safe_edge(APP_UI_SAFE_TOP, 12));

    _home_styles_cards(page);
    page->title = _home_styles_label(page->root, "", APP_THEME_FONT_BODY);
    lv_obj_align(page->title, LV_ALIGN_BOTTOM_MID, 0, -92);
    lv_obj_t *row = app_ui_button_row_create(page->root, 56);
    lv_obj_set_width(row, page->width - app_ui_safe_edge(APP_UI_SAFE_LEFT, 20) -
                     app_ui_safe_edge(APP_UI_SAFE_RIGHT, 20));
    lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -safe_bottom);
    page->choose = app_ui_button_create(row, "选图", _home_styles_choose, page);
    page->apply = app_ui_button_create(row, "使用", _home_styles_apply, page);
    lv_obj_set_flex_grow(page->choose, 3);
    lv_obj_set_flex_grow(page->apply, 4);
    page->timer = app_ui_timer_create_passive(_home_styles_tick, HOME_POLL_MS, page);
    _home_styles_show(page);
    _home_styles_slide(page, page->cards[page->draft.style].offset);
    if (page->browsing)
    {
        _home_gallery_open(page);
    }
}

static void _home_styles_resume(const app_manager_page_context_t *context)
{
    home_styles_page_t *page = context->state;
    if (page->timer != NULL)
    {
        lv_timer_resume(page->timer);
        lv_timer_ready(page->timer);
    }
    else
    {
        lv_obj_add_state(page->choose, LV_STATE_DISABLED);
        lv_obj_add_state(page->apply, LV_STATE_DISABLED);
        app_ui_toast_show(page->root, "内存不足");
    }
}

static esp_err_t _home_styles_pause(const app_manager_page_context_t *context)
{
    home_styles_page_t *page = context->state;
    if (page->save_barrier != NULL)
    {
        /* Navigation mounts the target before pausing this page. Let the
         * successful save request its own return with the committed face. */
        if (app_manager_is_transitioning())
        {
            return ESP_ERR_INVALID_STATE;
        }
        const esp_err_t err = chore_service_cancel(&page->save, 1000U);
        if (err != ESP_OK)
        {
            return err;
        }
        _home_styles_finish_save(page);
    }
    if (page->timer != NULL)
    {
        lv_timer_pause(page->timer);
    }
    (void)lv_anim_delete(page, _home_styles_slide);
    page->tracking = false;
    _home_styles_slide(page, page->cards[page->draft.style].offset);
    if (page->gallery.grid != NULL)
    {
        page->scroll_y = album_grid_scroll_y(page->gallery.grid);
    }
    _home_gallery_clear(&page->gallery);
    home_photo_pause(&page->photo);
    return ESP_OK;
}

static void _home_styles_unmount(const app_manager_page_context_t *context)
{
    home_styles_page_t *page = context->state;
    if (page->timer != NULL)
    {
        lv_timer_delete(page->timer);
        page->timer = NULL;
    }
    lv_obj_delete(page->root);
    memset(&page->today, 0, sizeof(page->today));
    memset(&page->tank, 0, sizeof(page->tank));
    home_photo_unmount(&page->photo);
    page->gallery = (home_gallery_t)
    {
        0
    };
    page->root = NULL;
    memset(page->cards, 0, sizeof(page->cards));
    page->title = NULL;
    page->choose = NULL;
    page->apply = NULL;
}

static esp_err_t _home_styles_stop(const app_manager_page_context_t *context)
{
    home_styles_page_t *page = context->state;
    photo_service_release(&page->photo.current);
    if (page->editing)
    {
        home_style_end_edit();
    }
    return ESP_OK;
}

static const app_manager_page_ops_t s_styles_ops =
{
    .start = _home_styles_start,
    .mount = _home_styles_mount,
    .resume = _home_styles_resume,
    .pause = _home_styles_pause,
    .unmount = _home_styles_unmount,
    .stop = _home_styles_stop,
};

const app_manager_page_definition_t home_styles_page_definition =
{
    .ops = &s_styles_ops, .memory_size = sizeof(home_styles_page_t),
};
