#include "album_grid.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "app_ui.h"
#include "app_ui_theme.h"

#define ALBUM_GRID_COLS 3
#define ALBUM_GRID_GAP 4
#define ALBUM_GRID_MAX_SLOT_ROWS 6
#define ALBUM_GRID_SLOT_COUNT (ALBUM_GRID_COLS * ALBUM_GRID_MAX_SLOT_ROWS)

typedef enum album_grid_slot_state
{
    ALBUM_GRID_SLOT_IDLE = 0,
    ALBUM_GRID_SLOT_NEED_LOAD,
    ALBUM_GRID_SLOT_LOADING,
    ALBUM_GRID_SLOT_READY,
    ALBUM_GRID_SLOT_CORRUPT
} album_grid_slot_state_t;

typedef struct album_grid_slot
{
    struct album_grid *grid;
    lv_obj_t *tile;
    lv_obj_t *image;
    lv_obj_t *placeholder;
    lv_image_dsc_t dsc;
    photo_job_t *job;
    uint32_t index;
    album_grid_slot_state_t state;
    bool mapped;
    bool dsc_valid;
} album_grid_slot_t;

struct album_grid
{
    lv_obj_t *root;
    lv_obj_t *extent;
    const photo_entry_t *entries;
    album_grid_slot_t slots[ALBUM_GRID_SLOT_COUNT];
    album_open_cb_t open;
    void *context;
    photo_job_t *active_job;
    album_grid_slot_t *active_slot;
    uint32_t count;
    uint32_t generation;
    uint32_t revision;
    int32_t row_count;
    int32_t slot_rows;
    int32_t viewport_w;
    int32_t viewport_h;
    int32_t tile_size;
    int32_t row_pitch;
    int32_t total_height;
    int32_t first_row;
};

static void _album_grid_sync(album_grid_t *grid);

static void _album_grid_drop_active(album_grid_t *grid)
{
    if (grid->active_job != NULL)
    {
        photo_service_release(&grid->active_job);
    }
    grid->active_slot = NULL;
}

static void _album_grid_show_loading(album_grid_slot_t *slot)
{
    slot->state = ALBUM_GRID_SLOT_NEED_LOAD;
    if (slot->image != NULL)
    {
        lv_obj_set_hidden(slot->image, true);
    }
    if (slot->placeholder != NULL)
    {
        lv_label_set_text(slot->placeholder, LV_SYMBOL_REFRESH);
        lv_obj_set_style_text_color(slot->placeholder, lv_color_hex(APP_UI_COLOR_MUTED), 0);
        lv_obj_align(slot->placeholder, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_hidden(slot->placeholder, false);
    }
}

static void _album_grid_show_corrupt(album_grid_slot_t *slot)
{
    slot->state = ALBUM_GRID_SLOT_CORRUPT;
    if (slot->image != NULL)
    {
        lv_obj_set_hidden(slot->image, true);
    }
    if (slot->placeholder != NULL)
    {
        lv_label_set_text(slot->placeholder, LV_SYMBOL_WARNING);
        lv_obj_set_style_text_color(slot->placeholder, lv_color_hex(APP_UI_COLOR_WARNING), 0);
        lv_obj_align(slot->placeholder, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_hidden(slot->placeholder, false);
    }
}

static void _album_grid_slot_clear(album_grid_t *grid, album_grid_slot_t *slot)
{
    if (grid->active_slot == slot)
    {
        _album_grid_drop_active(grid);
    }
    if (slot->dsc_valid)
    {
        lv_image_set_src(slot->image, NULL);
        lv_image_cache_drop(&slot->dsc);
    }
    if (slot->job != NULL)
    {
        photo_service_release(&slot->job);
    }
    memset(&slot->dsc, 0, sizeof(slot->dsc));
    slot->dsc_valid = false;
    slot->state = ALBUM_GRID_SLOT_IDLE;
    slot->mapped = false;
    slot->index = 0;
    if (slot->image != NULL)
    {
        lv_obj_set_hidden(slot->image, true);
    }
    if (slot->placeholder != NULL)
    {
        lv_obj_set_hidden(slot->placeholder, true);
    }
}

static void _album_grid_tile_clicked(lv_event_t *e)
{
    album_grid_slot_t *slot = (album_grid_slot_t *)lv_event_get_user_data(e);
    album_grid_t *grid;

    if (slot == NULL || slot->grid == NULL)
    {
        return;
    }
    grid = slot->grid;
    if (!slot->mapped || grid->open == NULL)
    {
        return;
    }
    grid->open(grid->context, slot->index);
}

static void _album_grid_scroll_cb(lv_event_t *e)
{
    album_grid_t *grid = (album_grid_t *)lv_event_get_user_data(e);

    if (grid != NULL)
    {
        _album_grid_sync(grid);
    }
}

static bool _album_grid_init_slot(album_grid_t *grid, album_grid_slot_t *slot,
                                  int32_t col, int32_t row)
{
    lv_obj_t *tile;
    lv_obj_t *image;
    lv_obj_t *placeholder;

    slot->grid = grid;
    slot->state = ALBUM_GRID_SLOT_IDLE;
    tile = lv_button_create(grid->extent);
    if (tile == NULL)
    {
        return false;
    }
    slot->tile = tile;
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, grid->tile_size, grid->tile_size);
    lv_obj_set_pos(tile, col * grid->row_pitch, row * grid->row_pitch);
    lv_obj_set_style_bg_color(tile, lv_color_hex(APP_UI_COLOR_SURFACE_LO), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tile, 0, 0);
    lv_obj_set_style_radius(tile, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_clip_corner(tile, true, 0);
    lv_obj_set_style_pad_all(tile, 0, 0);
    lv_obj_set_style_opa(tile, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_press_lock(tile, false);
    lv_obj_set_hidden(tile, true);
    lv_obj_add_event_cb(tile, _album_grid_tile_clicked, LV_EVENT_CLICKED, slot);

    image = lv_image_create(tile);
    if (image == NULL)
    {
        return false;
    }
    slot->image = image;
    lv_obj_set_size(image, grid->tile_size, grid->tile_size);
    lv_obj_align(image, LV_ALIGN_CENTER, 0, 0);
    app_ui_make_passive(image, false);
    lv_obj_set_hidden(image, true);

    placeholder = lv_label_create(tile);
    if (placeholder == NULL)
    {
        return false;
    }
    slot->placeholder = placeholder;
    lv_obj_set_style_text_color(placeholder, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_obj_set_style_text_align(placeholder, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(placeholder, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_clickable(placeholder, false);
    lv_obj_set_hidden(placeholder, true);
    return true;
}

static void _album_grid_sync(album_grid_t *grid)
{
    int32_t scroll_y;
    int32_t max_scroll;
    int32_t first_row;

    if (grid == NULL || grid->root == NULL || grid->row_pitch <= 0)
    {
        return;
    }
    scroll_y = lv_obj_get_scroll_y(grid->root);
    max_scroll = grid->total_height > grid->viewport_h ?
                 grid->total_height - grid->viewport_h : 0;
    if (scroll_y < 0)
    {
        scroll_y = 0;
    }
    if (scroll_y > max_scroll)
    {
        scroll_y = max_scroll;
    }
    first_row = scroll_y / grid->row_pitch;
    if (grid->row_count > 0 && first_row >= grid->row_count)
    {
        first_row = grid->row_count - 1;
    }
    if (first_row == grid->first_row)
    {
        return;
    }
    grid->first_row = first_row;

    /* Map logical rows onto a ring. Scrolling one row keeps all overlapping
     * images and their in-flight work, recycling only the departing row. */
    for (int32_t offset = 0; offset < grid->slot_rows; ++offset)
    {
        const int32_t row = first_row + offset;
        for (int32_t col = 0; col < ALBUM_GRID_COLS; ++col)
        {
            album_grid_slot_t *slot = &grid->slots[(row % grid->slot_rows) * ALBUM_GRID_COLS + col];
            const uint32_t index = (uint32_t)row * ALBUM_GRID_COLS + col;
            if (slot->mapped && slot->index == index)
            {
                continue;
            }
            _album_grid_slot_clear(grid, slot);
            lv_obj_set_hidden(slot->tile, index >= grid->count);
            if (index < grid->count)
            {
                slot->mapped = true;
                slot->index = index;
                lv_obj_set_pos(slot->tile, col * grid->row_pitch, row * grid->row_pitch);
                _album_grid_show_loading(slot);
            }
        }
    }
}

static void _album_grid_finish_load(album_grid_t *grid, const photo_result_t *result)
{
    album_grid_slot_t *slot = grid->active_slot;
    if (result->error != ESP_OK || result->pixels == NULL ||
            result->width == 0 || result->height == 0)
    {
        _album_grid_drop_active(grid);
        _album_grid_show_corrupt(slot);
        return;
    }

    slot->job = grid->active_job;
    grid->active_job = NULL;
    grid->active_slot = NULL;

    memset(&slot->dsc, 0, sizeof(slot->dsc));
    slot->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    slot->dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    slot->dsc.header.w = result->width;
    slot->dsc.header.h = result->height;
    slot->dsc.header.stride = (uint32_t)result->width * 2U;
    slot->dsc.data_size = (uint32_t)result->width * (uint32_t)result->height * 2U;
    slot->dsc.data = (const uint8_t *)result->pixels;
    slot->dsc_valid = true;

    if (slot->image != NULL)
    {
        /* Keep panoramas legible and avoid extreme magnification of tiny files. */
        const bool fill = result->width * 2 >= grid->tile_size &&
                          result->height * 2 >= grid->tile_size;
        lv_obj_set_size(slot->image, fill ? grid->tile_size : result->width,
                        fill ? grid->tile_size : result->height);
        lv_image_set_inner_align(slot->image, fill ? LV_IMAGE_ALIGN_COVER : LV_IMAGE_ALIGN_TOP_LEFT);
        lv_image_set_src(slot->image, &slot->dsc);
        lv_obj_align(slot->image, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_hidden(slot->image, false);
    }
    if (slot->placeholder != NULL)
    {
        lv_obj_set_hidden(slot->placeholder, true);
    }
    slot->state = ALBUM_GRID_SLOT_READY;
}

static void _album_grid_start_next(album_grid_t *grid)
{
    const int32_t slot_count = grid->slot_rows * ALBUM_GRID_COLS;
    for (int32_t i = 0; i < slot_count; ++i)
    {
        const int32_t start = grid->first_row % grid->slot_rows * ALBUM_GRID_COLS;
        album_grid_slot_t *slot = &grid->slots[(start + i) % slot_count];
        if (!slot->mapped || slot->state != ALBUM_GRID_SLOT_NEED_LOAD)
        {
            continue;
        }
        const char *name = grid->entries[slot->index].name;
        esp_err_t err = photo_service_load(&grid->active_job, name, grid->generation,
                                           grid->revision, grid->tile_size, grid->tile_size);
        if (err == ESP_OK)
        {
            grid->active_slot = slot;
            slot->state = ALBUM_GRID_SLOT_LOADING;
        }
        else if (err != ESP_ERR_TIMEOUT)
        {
            _album_grid_show_corrupt(slot);
        }
        return;
    }
}

album_grid_t *album_grid_create(lv_obj_t *parent, const photo_result_t *index,
                                int32_t scroll_y, album_open_cb_t open, void *context)
{
    album_grid_t *grid = NULL;
    int64_t row_count;
    int64_t total_height;
    int32_t tile_size;
    int32_t visible_rows;
    int32_t slot_rows;
    int32_t max_scroll;
    int32_t clamped_scroll;

    if (parent == NULL || index == NULL || index->entries == NULL ||
            index->count == 0)
    {
        return NULL;
    }

    grid = (album_grid_t *)calloc(1, sizeof(*grid));
    if (grid == NULL)
    {
        return NULL;
    }

    grid->viewport_w = lv_obj_get_width(parent);
    grid->viewport_h = lv_obj_get_height(parent);
    tile_size = (grid->viewport_w - (ALBUM_GRID_COLS - 1) * ALBUM_GRID_GAP) /
                ALBUM_GRID_COLS;
    if (tile_size <= 0 || grid->viewport_h <= 0)
    {
        goto exit;
    }

    grid->entries = index->entries;
    grid->count = index->count;
    grid->generation = index->generation;
    grid->revision = index->revision;
    grid->open = open;
    grid->context = context;
    grid->tile_size = tile_size;
    grid->row_pitch = tile_size + ALBUM_GRID_GAP;
    grid->first_row = -1;

    row_count = ((int64_t)index->count + ALBUM_GRID_COLS - 1) / ALBUM_GRID_COLS;
    grid->row_count = (int32_t)row_count;
    total_height = row_count * grid->row_pitch - ALBUM_GRID_GAP;
    if (total_height > INT32_MAX)
    {
        total_height = INT32_MAX;
    }
    grid->total_height = (int32_t)total_height;

    visible_rows = (grid->viewport_h + grid->row_pitch - 1) / grid->row_pitch;
    slot_rows = visible_rows + 2;
    if (slot_rows > grid->row_count)
    {
        slot_rows = grid->row_count;
    }
    if (slot_rows > ALBUM_GRID_MAX_SLOT_ROWS)
    {
        slot_rows = ALBUM_GRID_MAX_SLOT_ROWS;
    }
    grid->slot_rows = slot_rows;

    grid->root = lv_obj_create(parent);
    if (grid->root == NULL)
    {
        goto exit;
    }
    lv_obj_remove_style_all(grid->root);
    lv_obj_set_pos(grid->root, 0, 0);
    lv_obj_set_size(grid->root, grid->viewport_w, grid->viewport_h);
    app_ui_make_passive(grid->root, true);
    lv_obj_set_scroll_dir(grid->root, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid->root, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_color(grid->root, lv_color_hex(APP_UI_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(grid->root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(grid->root, 0, 0);
    lv_obj_set_style_radius(grid->root, 0, 0);
    lv_obj_set_style_pad_all(grid->root, 0, 0);

    grid->extent = lv_obj_create(grid->root);
    if (grid->extent == NULL)
    {
        goto exit;
    }
    lv_obj_remove_style_all(grid->extent);
    lv_obj_set_pos(grid->extent, 0, 0);
    lv_obj_set_size(grid->extent, grid->viewport_w, grid->total_height);
    lv_obj_set_style_bg_opa(grid->extent, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid->extent, 0, 0);
    lv_obj_set_clickable(grid->extent, false);
    lv_obj_set_scrollable(grid->extent, false);

    for (int32_t i = 0; i < slot_rows * ALBUM_GRID_COLS; ++i)
    {
        if (!_album_grid_init_slot(grid, &grid->slots[i],
                                   i % ALBUM_GRID_COLS, i / ALBUM_GRID_COLS))
        {
            goto exit;
        }
    }

    lv_obj_add_event_cb(grid->root, _album_grid_scroll_cb, LV_EVENT_SCROLL, grid);
    lv_obj_update_layout(grid->root);

    max_scroll = grid->total_height > grid->viewport_h ?
                 grid->total_height - grid->viewport_h : 0;
    clamped_scroll = scroll_y;
    if (clamped_scroll < 0)
    {
        clamped_scroll = 0;
    }
    if (clamped_scroll > max_scroll)
    {
        clamped_scroll = max_scroll;
    }
    lv_obj_scroll_to_y(grid->root, clamped_scroll, LV_ANIM_OFF);
    _album_grid_sync(grid);
    return grid;

exit:
    album_grid_destroy(grid);
    return NULL;
}

void album_grid_tick(album_grid_t *grid)
{
    const photo_result_t *result;

    if (grid == NULL || grid->root == NULL)
    {
        return;
    }
    _album_grid_sync(grid);
    if (grid->active_job != NULL)
    {
        result = photo_service_poll(grid->active_job);
        if (result == NULL)
        {
            return;
        }
        _album_grid_finish_load(grid, result);
    }
    _album_grid_start_next(grid);
}

int32_t album_grid_scroll_y(const album_grid_t *grid)
{
    if (grid == NULL || grid->root == NULL)
    {
        return 0;
    }
    return lv_obj_get_scroll_y(grid->root);
}

void album_grid_destroy(album_grid_t *grid)
{
    if (grid == NULL)
    {
        return;
    }
    _album_grid_drop_active(grid);
    for (int32_t i = 0; i < ALBUM_GRID_SLOT_COUNT; ++i)
    {
        _album_grid_slot_clear(grid, &grid->slots[i]);
    }
    if (grid->root != NULL)
    {
        lv_obj_delete(grid->root);
    }
    free(grid);
}
