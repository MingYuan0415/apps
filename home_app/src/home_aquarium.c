#include "home_aquarium.h"

#include "app_image_ids.h"
#include "app_ui.h"
#include "esp_heap_caps.h"

#include <string.h>

#define HOME_PIXEL 4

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

static void _home_tank_digits(home_aquarium_t *tank)
{
    const int width = tank->school.width;
    int x = (width - 54) / 2;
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
                    uint16_t *block = tank->water + (12 + row * 2) * width + x + col * 2;
                    block[0] = block[1] = block[width] = block[width + 1] = 0xFFBB;
                }
            }
        }
        x += 2 * (columns + 1);
    }
}

static void _home_tank_backdrop(home_aquarium_t *tank)
{
    const lv_image_dsc_t *scene = NULL;
    (void)app_manager_get_image(APP_IMAGE_HOME_TANK, &scene);
    const int width = tank->school.width;
    const int height = tank->school.height;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            uint16_t color = 0x09CA;
            if (scene != NULL)
            {
                const int sx = x * scene->header.w / width;
                const int sy = y * scene->header.h / height;
                memcpy(&color, scene->data + sy * scene->header.stride + sx * 2, sizeof(color));
            }
            if (!tank->day)
            {
                /* Dim each RGB565 channel by one eighth. */
                color -= (color & 0xC718U) >> 3;
            }
            tank->water[y * width + x] = color;
        }
    }
    _home_tank_digits(tank);
}

static void _home_tank_fish(home_aquarium_t *tank, int index, uint16_t *pixels)
{
    const home_school_t *school = &tank->school;
    const home_fish_t *fish = &school->fish[index];
    const lv_image_dsc_t *atlas = tank->fish;
    const uint8_t *alpha = atlas->data + atlas->header.h * atlas->header.stride;
    const int x = (int)fish->x;
    const int y = (int)fish->y;
    const int direction = fish->left ? -1 : 1;
    const int phase = (school->frame / 3U + index) % 4U;
    const int flick = phase == 1 ? 1 : phase == 3 ? -1 : 0;
    for (int row = 0; row < HOME_FISH_HEIGHT; ++row)
    {
        const int offset = row * (atlas->header.stride / 2) + index * HOME_FISH_WIDTH;
        for (int col = 0; col < HOME_FISH_WIDTH; ++col)
        {
            if (alpha[offset + col] < 128U)
            {
                continue;
            }
            const int px = x + (col - HOME_FISH_WIDTH / 2) * direction;
            const int py = y + row - HOME_FISH_HEIGHT / 2 + (col < 5 ? flick : 0);
            memcpy(&pixels[py * school->width + px], atlas->data + (offset + col) * 2, 2);
        }
    }
    if (fish->bubble)
    {
        const int center = (fish->bubble_y - HOME_BUBBLE_FRAMES + fish->bubble) *
                           school->width + fish->bubble_x;
        pixels[center - 1] = pixels[center + 1] = 0x46B6;
        pixels[center - school->width] = pixels[center + school->width] = 0xBFFF;
    }
}

static void _home_tank_draw(home_aquarium_t *tank)
{
    const home_school_t *school = &tank->school;
    uint16_t *pixels = (uint16_t *)tank->frame.data;
    memcpy(pixels, tank->water, tank->frame.data_size);
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        _home_tank_fish(tank, i, pixels);
    }
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        const home_pellet_t *drop = &school->food[i];
        if (drop->age == 0)
        {
            continue;
        }
        const int pos = drop->y * school->width + drop->x;
        pixels[pos] = 0xFF94;
        pixels[pos + 1] = pixels[pos + school->width] = 0xFD44;
        pixels[pos + school->width + 1] = 0xC2A3;
        if (drop->age < 8 && i % 3 == 0)
        {
            const int radius = 3 + drop->age / 2;
            const int center = pos + 3 - school->width * 2;
            if (drop->x + 3 >= radius && drop->x + 3 + radius < school->width)
            {
                pixels[center - radius] = pixels[center + radius] = 0x77DE;
                pixels[center - radius + 1 - school->width] = 0x77DE;
                pixels[center + radius - 1 - school->width] = 0x77DE;
            }
        }
    }
}

bool home_aquarium_create(home_aquarium_t *tank, lv_obj_t *parent)
{
    lv_display_t *display = lv_obj_get_display(parent);
    const int width = lv_display_get_horizontal_resolution(display) / HOME_PIXEL;
    const int height = lv_display_get_vertical_resolution(display) / HOME_PIXEL;
    if (app_manager_get_image(APP_IMAGE_HOME_FISH, &tank->fish) != ESP_OK)
    {
        return false;
    }
    const size_t bytes = width * height * sizeof(uint16_t);
    uint16_t *pixels = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, bytes * 2U,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (pixels == NULL)
    {
        return false;
    }
    home_school_init(&tank->school, width, height);
    tank->frame = (lv_image_dsc_t)
    {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = width, .h = height, .stride = width * 2
                  },
        .data_size = bytes, .data = (const uint8_t *)pixels,
    };
    tank->water = pixels + width * height;
    tank->image = lv_image_create(parent);
    app_ui_make_passive(tank->image, false);
    /* Overscan the last grid cell so the scaled image reaches the edges. */
    lv_obj_set_size(tank->image, LV_PCT(102), LV_PCT(101));
    lv_obj_align(tank->image, LV_ALIGN_TOP_MID, 1, 0);
    lv_image_set_antialias(tank->image, false);
    lv_image_set_inner_align(tank->image, LV_IMAGE_ALIGN_STRETCH);
    home_aquarium_clock(tank, "--:--", -1);
    lv_image_set_src(tank->image, &tank->frame);
    return true;
}

void home_aquarium_clock(home_aquarium_t *tank, const char *time, int hour)
{
    const bool day = hour >= 6 && hour < 18;
    if (tank->image == NULL || (day == tank->day && strcmp(time, tank->time) == 0))
    {
        return;
    }
    tank->day = day;
    memcpy(tank->time, time, sizeof(tank->time));
    _home_tank_backdrop(tank);
    _home_tank_draw(tank);
    lv_obj_invalidate(tank->image);
}

/* The live image starts at the screen origin. Include the next step and
 * the tail flick in the old sprite's dirty rectangle. */
static void _home_tank_damage(home_aquarium_t *tank, int x, int y, int radius, int above, int below)
{
    const lv_area_t area =
    {
        .x1 = (x - radius - 1) * HOME_PIXEL, .y1 = (y - above - 1) * HOME_PIXEL,
        .x2 = (x + radius + 2) * HOME_PIXEL - 1, .y2 = (y + below + 2) * HOME_PIXEL - 1,
    };
    lv_obj_invalidate_area(tank->image, &area);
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
        _home_tank_damage(tank, fish->x, fish->y, 14, 13, 13);
        if (fish->bubble)
        {
            _home_tank_damage(tank, fish->bubble_x, fish->bubble_y, 1, HOME_BUBBLE_FRAMES, 1);
        }
    }
    _home_tank_food_damage(tank);
    home_school_step(&tank->school);
    _home_tank_draw(tank);
}

void home_aquarium_feed(home_aquarium_t *tank, lv_point_t point)
{
    _home_tank_food_damage(tank);
    home_school_feed(&tank->school, point.x / HOME_PIXEL, point.y / HOME_PIXEL);
    _home_tank_draw(tank);
    _home_tank_food_damage(tank);
}

void home_aquarium_release(home_aquarium_t *tank)
{
    if (tank->frame.data != NULL)
    {
        lv_image_cache_drop(&tank->frame);
        heap_caps_free((void *)tank->frame.data);
    }
    *tank = (home_aquarium_t)
    {
        0
    };
}
