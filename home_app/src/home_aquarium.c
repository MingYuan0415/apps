#include "home_aquarium.h"

#include "app_image_ids.h"
#include "app_ui.h"
#include "home_artwork.h"

#include <string.h>

/* Five-bit rows for decimal digits, colon and uncalibrated time. */
static const uint8_t s_digits[][7] =
{
    {14, 27, 27, 27, 27, 27, 14},
    {6, 14, 6, 6, 6, 6, 31},
    {14, 27, 3, 6, 12, 24, 31},
    {30, 3, 3, 14, 3, 3, 30},
    {3, 7, 15, 27, 31, 3, 3},
    {31, 24, 24, 30, 3, 3, 30},
    {14, 24, 24, 30, 27, 27, 14},
    {31, 3, 6, 6, 12, 12, 12},
    {14, 27, 27, 14, 27, 27, 14},
    {14, 27, 27, 15, 3, 3, 14},
    {0, 0, 2, 0, 2, 0, 0},
    {0, 0, 0, 31, 0, 0, 0}
};

static lv_obj_t *_home_tank_layer(lv_obj_t *parent, int width, int height,
                                  lv_event_cb_t draw, void *data)
{
    lv_obj_t *layer = lv_obj_create(parent);
    if (layer == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, width, height);
    app_ui_make_passive(layer, false);
    lv_obj_add_event_cb(layer, draw, LV_EVENT_DRAW_MAIN, data);
    return layer;
}

static void _home_tank_block(lv_layer_t *layer, int x, int y, int size, uint32_t color)
{
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_color_hex(color);
    rect.bg_opa = LV_OPA_COVER;
    const lv_area_t area = {.x1 = x, .y1 = y, .x2 = x + size - 1, .y2 = y + size - 1};
    lv_draw_rect(layer, &rect, &area);
}

/* Clock redraws stay above the swimming lanes. */
static void _home_tank_digits(lv_event_t *event)
{
    const home_aquarium_t *tank = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(tank->clock, &area);
    const int size = tank->unit * 2;
    int x = area.x1;
    for (int i = 0; i < 5; ++i)
    {
        const char c = tank->time[i];
        const int glyph = c == ':' ? 10 : c == '-' ? 11 : c - '0';
        const int columns = c == ':' ? 3 : 5;
        for (int row = 0; row < 7; ++row)
        {
            for (int col = 0; col < columns; ++col)
            {
                if (s_digits[glyph][row] & (1U << (columns - 1 - col)))
                {
                    _home_tank_block(layer, x + col * size, area.y1 + row * size, size, 0xFFF7DE);
                }
            }
        }
        x += size * (columns + 1);
    }
}

static void _home_fish_blit(lv_layer_t *layer, const lv_image_dsc_t *image, int x, int y)
{
    lv_draw_image_dsc_t draw;
    lv_draw_image_dsc_init(&draw);
    draw.src = image;
    const lv_area_t area =
    {
        .x1 = x, .y1 = y, .x2 = x + image->header.w - 1, .y2 = y + image->header.h - 1,
    };
    lv_draw_image(layer, &draw, &area);
}

static void _home_fish_draw(lv_event_t *event)
{
    const home_sprite_t *sprite = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t bounds;
    lv_obj_get_coords(sprite->object, &bounds);
    const lv_image_dsc_t *body = sprite->body[sprite->left];
    const lv_image_dsc_t *tail = sprite->tail[sprite->left];
    const int y = bounds.y1 + (lv_area_get_height(&bounds) - body->header.h) / 2;
    const int body_x = sprite->left ? bounds.x1 : bounds.x1 + tail->header.w;
    const int tail_x = sprite->left ? bounds.x1 + body->header.w : bounds.x1;
    _home_fish_blit(layer, body, body_x, y);
    _home_fish_blit(layer, tail, tail_x, y + sprite->flick);
}

static void _home_fish_place(home_aquarium_t *tank)
{
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        home_sprite_t *sprite = &tank->sprites[i];
        const home_fish_t *fish = &tank->school.fish[i];
        const int phase = (tank->school.frame / 3U + i) % 4U;
        const int flick = phase == 1 ? tank->unit : phase == 3 ? -tank->unit : 0;
        if (sprite->left != fish->left || sprite->flick != flick)
        {
            sprite->left = fish->left;
            sprite->flick = flick;
            lv_obj_invalidate(sprite->object);
        }
        /* Reflect around the same logical center used by the mouth hit test. */
        lv_obj_set_pos(sprite->object,
                       ((int)fish->x - HOME_FISH_WIDTH / 2 + fish->left) * tank->unit,
                       ((int)fish->y - HOME_FISH_HEIGHT / 2 - 1) * tank->unit);
    }
}

static void _home_tank_food(lv_event_t *event)
{
    const home_aquarium_t *tank = lv_event_get_user_data(event);
    const home_school_t *school = &tank->school;
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t bounds;
    lv_obj_get_coords(tank->food, &bounds);
    const int unit = tank->unit;
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        const home_fish_t *fish = &school->fish[i];
        if (fish->bubble)
        {
            const int x = bounds.x1 + fish->bubble_x * unit;
            const int y = bounds.y1 + (fish->bubble_y - HOME_BUBBLE_FRAMES + fish->bubble) * unit;
            _home_tank_block(layer, x - unit, y, unit, 0x42D7B5);
            _home_tank_block(layer, x + unit, y, unit, 0x42D7B5);
            _home_tank_block(layer, x, y - unit, unit, 0xBDFFFF);
            _home_tank_block(layer, x, y + unit, unit, 0xBDFFFF);
        }
    }
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        const home_pellet_t *drop = &school->food[i];
        if (drop->age == 0)
        {
            continue;
        }
        const int x = bounds.x1 + drop->x * unit;
        const int y = bounds.y1 + drop->y * unit;
        _home_tank_block(layer, x, y, unit, 0xFFF3A5);
        _home_tank_block(layer, x + unit, y, unit, 0xFFB642);
        _home_tank_block(layer, x, y + unit, unit, 0xFFB642);
        _home_tank_block(layer, x + unit, y + unit, unit, 0xC65529);
        if (drop->age < 8 && i % 3 == 0)
        {
            const int radius = (3 + drop->age / 2) * unit;
            const int center = x + 3 * unit;
            _home_tank_block(layer, center - radius, y - 2 * unit, unit, 0x73FFDE);
            _home_tank_block(layer, center + radius, y - 2 * unit, unit, 0x73FFDE);
            _home_tank_block(layer, center - radius + unit, y - 3 * unit, unit, 0x73FFDE);
            _home_tank_block(layer, center + radius - unit, y - 3 * unit, unit, 0x73FFDE);
        }
    }
}

bool home_aquarium_create(home_aquarium_t *tank, lv_obj_t *parent, bool preview)
{
    /* Resolve both directions once. Draw callbacks only borrow immutable
     * artwork and never allocate or transform a framebuffer. */
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        home_sprite_t *sprite = &tank->sprites[i];
        for (int left = 0; left < 2; ++left)
        {
            const uint32_t body = APP_IMAGE_HOME_FISH_PART(i, preview, left, 0U);
            const uint32_t tail = APP_IMAGE_HOME_FISH_PART(i, preview, left, 1U);
            if (app_manager_get_image(body, &sprite->body[left]) != ESP_OK ||
                    app_manager_get_image(tail, &sprite->tail[left]) != ESP_OK)
            {
                return false;
            }
        }
    }
    const uint32_t id = preview ? APP_IMAGE_HOME_TANK_CARD : APP_IMAGE_HOME_TANK;
    lv_point_t size;
    tank->backdrop = home_artwork_create(parent, id, &size);
    if (tank->backdrop == NULL)
    {
        return false;
    }
    tank->strip_count = lv_obj_get_child_count(tank->backdrop);
    const int unit = preview ? HOME_CARD_PIXEL : HOME_PIXEL;
    tank->unit = unit;
    home_school_init(&tank->school, size.x / unit, size.y / unit);
    tank->clock = _home_tank_layer(tank->backdrop, 54 * unit, 14 * unit, _home_tank_digits, tank);
    if (tank->clock == NULL)
    {
        goto failed;
    }
    lv_obj_align(tank->clock, LV_ALIGN_TOP_MID, 0, 12 * unit);
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        home_sprite_t *sprite = &tank->sprites[i];
        sprite->object = _home_tank_layer(tank->backdrop, HOME_FISH_WIDTH * unit,
                                          (HOME_FISH_HEIGHT + 2) * unit, _home_fish_draw, sprite);
        if (sprite->object == NULL)
        {
            goto failed;
        }
    }
    _home_fish_place(tank);
    if (!preview)
    {
        tank->food = _home_tank_layer(tank->backdrop, LV_PCT(100), LV_PCT(100), _home_tank_food, tank);
        if (tank->food == NULL)
        {
            goto failed;
        }
    }
    home_aquarium_clock(tank, "--:--", -1);
    return true;

failed:
    lv_obj_delete(tank->backdrop);
    tank->backdrop = NULL;
    return false;
}

void home_aquarium_clock(home_aquarium_t *tank, const char *time, int hour)
{
    if (tank->backdrop == NULL)
    {
        return;
    }
    const bool day = hour >= 6 && hour < 18;
    if (tank->time[0] == '\0' || day != tank->day)
    {
        tank->day = day;
        for (uint32_t i = 0; i < tank->strip_count; ++i)
        {
            lv_obj_t *strip = lv_obj_get_child(tank->backdrop, i);
            lv_obj_set_style_image_recolor(strip, lv_color_black(), 0);
            lv_obj_set_style_image_recolor_opa(strip, day ? LV_OPA_TRANSP : 32, 0);
        }
    }
    if (strcmp(time, tank->time) != 0)
    {
        memcpy(tank->time, time, sizeof(tank->time));
        lv_obj_invalidate(tank->clock);
    }
}

/* The live food layer starts at screen origin. Include the next one-cell
 * step so both the old and new positions are refreshed after a tick. */
static void _home_tank_damage(home_aquarium_t *tank, int x, int y, int radius, int above, int below)
{
    const lv_area_t area =
    {
        .x1 = (x - radius - 1) * HOME_PIXEL, .y1 = (y - above - 1) * HOME_PIXEL,
        .x2 = (x + radius + 2) * HOME_PIXEL - 1, .y2 = (y + below + 2) * HOME_PIXEL - 1,
    };
    lv_obj_invalidate_area(tank->food, &area);
}

static void _home_tank_food_damage(home_aquarium_t *tank)
{
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        const home_pellet_t *drop = &tank->school.food[i];
        if (drop->age > 0)
        {
            _home_tank_damage(tank, drop->x, drop->y, 10, 4, 3);
        }
    }
}

void home_aquarium_tick(lv_timer_t *timer)
{
    home_aquarium_t *tank = lv_timer_get_user_data(timer);
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        const home_fish_t *fish = &tank->school.fish[i];
        if (fish->bubble)
        {
            _home_tank_damage(tank, fish->bubble_x, fish->bubble_y, 1, HOME_BUBBLE_FRAMES, 1);
        }
    }
    _home_tank_food_damage(tank);
    home_school_step(&tank->school);
    _home_fish_place(tank);
}

void home_aquarium_feed(home_aquarium_t *tank, lv_point_t point)
{
    _home_tank_food_damage(tank);
    home_school_feed(&tank->school, point.x / HOME_PIXEL, point.y / HOME_PIXEL);
    _home_tank_food_damage(tank);
}
