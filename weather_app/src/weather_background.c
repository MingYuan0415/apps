#include "weather_background.h"

#include "app_ui.h"
#include "esp_heap_caps.h"
#include <stddef.h>
#include <string.h>

#define WEATHER_BACKGROUND_HORIZON_SIZE 520
#define WEATHER_BACKGROUND_HORIZON_TOP_INSET 140
#define WEATHER_SKY_PATTERN_WIDTH 4U
#define WEATHER_SKY_FALLBACK_WIDTH 32U

enum
{
    WEATHER_CLOUD_LEFT = 0,
    WEATHER_CLOUD_RIGHT,
    WEATHER_CLOUD_CROWN,
    WEATHER_CLOUD_BASE,
};

typedef struct
{
    int32_t size;
    int32_t x;
    int32_t y;
    lv_opa_t opacity;
} weather_background_star_t;

typedef struct
{
    int32_t width;
    int32_t height;
    int32_t x;
    int32_t y;
} weather_background_cloud_part_t;

typedef struct
{
    int32_t x;
    int32_t y;
    lv_opa_t opacity;
} weather_background_sparkle_t;

typedef struct
{
    uint8_t width_percent;
    int32_t height;
    int32_t radius;
    bool align_right;
    int32_t x;
    int32_t y;
} weather_background_fog_t;

typedef struct
{
    uint32_t celestial;
    uint32_t motif;
    uint32_t motif_hi;
    bool muted;
} weather_background_paint_t;

/* 4x4 Bayer matrix used by the tiled RGB565 sky strip. */
static const uint8_t s_bayer[16] =
{
    0U, 8U, 2U, 10U,
    12U, 4U, 14U, 6U,
    3U, 11U, 1U, 9U,
    15U, 7U, 13U, 5U,
};

static const weather_background_star_t s_stars[WEATHER_BACKGROUND_STAR_COUNT] =
{
    { 3, 34, 88, 190 },
    { 2, 70, 132, 130 },
    { 4, 108, 54, 180 },
    { 2, 146, 158, 110 },
    { 3, 182, 76, 220 },
    { 2, 216, 118, 140 },
    { 3, 250, 60, 170 },
    { 2, 286, 140, 110 },
    { 3, 302, 40, 210 },
    { 2, 58, 184, 90 },
    { 3, 196, 190, 140 },
    { 2, 128, 206, 100 },
    { 2, 24, 160, 110 },
    { 3, 270, 196, 130 },
    { 2, 92, 216, 100 },
    { 2, 224, 30, 150 },
};

static const weather_background_sparkle_t
s_sparkles[WEATHER_BACKGROUND_SPARKLE_COUNT] =
{
    { 150, 50, 210 },
    { 234, 164, 170 },
};

static const weather_background_cloud_part_t
s_cloud_a[WEATHER_BACKGROUND_CLOUD_PARTS] =
{
    [WEATHER_CLOUD_LEFT] = { 40, 40, -100, 98 },
    [WEATHER_CLOUD_RIGHT] = { 36, 36, -22, 102 },
    [WEATHER_CLOUD_CROWN] = { 60, 60, -48, 80 },
    [WEATHER_CLOUD_BASE] = { 140, 28, -14, 118 },
};

static const weather_background_cloud_part_t
s_cloud_b[WEATHER_BACKGROUND_CLOUD_PARTS] =
{
    [WEATHER_CLOUD_LEFT] = { 30, 30, -124, 150 },
    [WEATHER_CLOUD_RIGHT] = { 26, 26, -48, 156 },
    [WEATHER_CLOUD_CROWN] = { 44, 44, -76, 142 },
    [WEATHER_CLOUD_BASE] = { 108, 22, -42, 164 },
};

static const weather_background_fog_t
s_fog[WEATHER_BACKGROUND_FOG_COUNT] =
{
    { 58U, 10, 5, true, -8, 116 },
    { 44U, 8, 4, false, 20, 164 },
    { 52U, 9, 4, true, -34, 222 },
};

static const int32_t s_particle_x[WEATHER_BACKGROUND_PARTICLE_COUNT] =
{
    26, 64, 102, 140, 178, 216, 254, 308,
};

static const int32_t s_particle_y[WEATHER_BACKGROUND_PARTICLE_COUNT] =
{
    76, 128, 108, 182, 158, 226, 198, 252,
};

static lv_obj_t *_weather_background_object(lv_obj_t *parent)
{
    lv_obj_t *object = lv_obj_create(parent);
    if (object == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(object);
    app_ui_make_passive(object, false);
    return object;
}

static uint32_t _weather_background_mix(uint32_t from, uint32_t to,
                                        unsigned amount)
{
    uint32_t result = 0U;
    for (unsigned shift = 0U; shift <= 16U; shift += 8U)
    {
        const uint32_t a = (from >> shift) & 0xFFU;
        const uint32_t b = (to >> shift) & 0xFFU;
        const uint32_t mixed = (a * (255U - amount) + b * amount + 127U) /
                               255U;
        result |= mixed << shift;
    }
    return result;
}

static lv_opa_t _weather_background_scale_opa(lv_opa_t opacity,
        unsigned amount)
{
    return (lv_opa_t)((unsigned)opacity * amount / 255U);
}

static bool _weather_background_paint(const weather_sky_selection_t *selection,
                                      weather_background_paint_t *paint)
{
    if (selection == NULL || paint == NULL ||
            selection->quality == WEATHER_SKY_QUALITY_PREVIOUS ||
            selection->quality == WEATHER_SKY_QUALITY_UNAVAILABLE)
    {
        return false;
    }
    const weather_palette_t *palette =
        weather_theme_palette(selection->family, selection->phase);
    paint->muted = selection->quality == WEATHER_SKY_QUALITY_MUTED;
    paint->celestial = _weather_background_mix(palette->celestial, palette->scrim,
        WEATHER_SKY_CELESTIAL_SHADE);
    paint->motif = _weather_background_mix(palette->motif, palette->scrim,
                                           WEATHER_SKY_MOTIF_SHADE);
    paint->motif_hi = _weather_background_mix(palette->motif_hi, palette->scrim,
        WEATHER_SKY_MOTIF_SHADE);
    if (paint->muted)
    {
        paint->celestial = _weather_background_mix(paint->celestial,
            palette->sky_mid, 48U);
        paint->motif = _weather_background_mix(paint->motif,
                                               palette->sky_mid, 56U);
        paint->motif_hi = _weather_background_mix(paint->motif_hi,
            palette->sky_mid, 56U);
    }
    return true;
}

static uint32_t _weather_background_dither_channel(uint32_t value,
        unsigned bits, uint32_t threshold)
{
    const uint32_t levels = (1U << bits) - 1U;
    const uint32_t numerator = value * levels * 32U +
                               255U * (2U * threshold + 1U);
    const uint32_t quantized = numerator / (255U * 32U);
    return quantized > levels ? levels : quantized;
}

static bool _weather_background_update_sky(weather_background_t *background, uint32_t tile_width)
{
    const int32_t height = background->height;
    const size_t bytes = (size_t)height * tile_width * sizeof(uint16_t);
    if (background->sky_pixels == NULL || background->sky_dsc.data_size != bytes)
    {
        lv_free(background->sky_pixels);
        background->sky_pixels = lv_malloc(bytes);
        if (background->sky_pixels == NULL)
        {
            return false;
        }
    }

    const weather_palette_t *palette =
        weather_theme_palette(background->selection.family,
                              background->selection.phase);
    uint16_t *pixels = (uint16_t *)(void *)background->sky_pixels;
    for (uint32_t row = 0U; row < (uint32_t)height; ++row)
    {
        const uint32_t rgb = weather_theme_sky_row(palette, row,
            (uint32_t)height);
        const uint32_t red = (rgb >> 16) & 0xFFU;
        const uint32_t green = (rgb >> 8) & 0xFFU;
        const uint32_t blue = rgb & 0xFFU;
        for (uint32_t column = 0U; column < WEATHER_SKY_PATTERN_WIDTH; ++column)
        {
            const uint32_t threshold =
                s_bayer[(row & 3U) * WEATHER_SKY_PATTERN_WIDTH + column];
            const uint32_t r5 = _weather_background_dither_channel(red, 5U,
                threshold);
            const uint32_t g6 = _weather_background_dither_channel(green, 6U,
                threshold);
            const uint32_t b5 = _weather_background_dither_channel(blue, 5U,
                threshold);
            pixels[row * tile_width + column] =
                (uint16_t)((r5 << 11U) | (g6 << 5U) | b5);
        }
        uint16_t *line = pixels + row * tile_width;
        for (uint32_t filled = WEATHER_SKY_PATTERN_WIDTH; filled < tile_width; filled *= 2U)
        {
            memcpy(line + filled, line, filled * sizeof(*line));
        }
    }

    memset(&background->sky_dsc, 0, sizeof(background->sky_dsc));
    background->sky_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    background->sky_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    background->sky_dsc.header.flags = 0U;
    background->sky_dsc.header.w = tile_width;
    background->sky_dsc.header.h = (uint16_t)height;
    background->sky_dsc.header.stride = tile_width * 2U;
    background->sky_dsc.data_size = (uint32_t)bytes;
    background->sky_dsc.data = background->sky_pixels;
    lv_image_set_src(background->sky_image, &background->sky_dsc);
    lv_image_set_inner_align(background->sky_image, LV_IMAGE_ALIGN_TILE);
    return true;
}

static void _weather_background_draw_rect(lv_layer_t *layer,
        const lv_area_t *origin, int32_t x, int32_t y, int32_t width,
        int32_t height, int32_t radius, uint32_t color, lv_opa_t opacity)
{
    if (layer == NULL || width <= 0 || height <= 0 ||
            opacity == LV_OPA_TRANSP)
    {
        return;
    }
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.base.layer = layer;
    dsc.bg_color = lv_color_hex(color);
    dsc.bg_opa = opacity;
    dsc.radius = radius;
    lv_area_t area =
    {
        .x1 = origin->x1 + x,
        .y1 = origin->y1 + y,
        .x2 = origin->x1 + x + width - 1,
        .y2 = origin->y1 + y + height - 1,
    };
    lv_draw_rect(layer, &dsc, &area);
}

static void _weather_background_draw_cloud(lv_layer_t *layer,
        const lv_area_t *origin, int32_t width,
        const weather_background_cloud_part_t *spec,
        uint32_t body, uint32_t crown)
{
    for (unsigned index = 0U; index < WEATHER_BACKGROUND_CLOUD_PARTS;
            ++index)
    {
        const weather_background_cloud_part_t *part = &spec[index];
        const int32_t radius = part->height >= part->width ?
                               LV_RADIUS_CIRCLE : part->height / 2;
        _weather_background_draw_rect(layer, origin,
                                      width + part->x - part->width, part->y,
                                      part->width, part->height, radius,
                                      index == WEATHER_CLOUD_CROWN ? crown : body,
                                      LV_OPA_COVER);
    }
}

static void _weather_background_draw_stars(lv_layer_t *layer,
        const lv_area_t *origin, uint32_t celestial, bool muted,
        bool clouded, bool sparkle)
{
    unsigned factor = muted ? 145U : 255U;
    if (clouded)
    {
        factor = factor * 190U / 255U;
    }
    for (unsigned index = 0U; index < WEATHER_BACKGROUND_STAR_COUNT;
            ++index)
    {
        const weather_background_star_t *star = &s_stars[index];
        _weather_background_draw_rect(layer, origin, star->x, star->y,
                                      star->size, star->size, LV_RADIUS_CIRCLE,
                                      celestial,
                                      _weather_background_scale_opa(star->opacity,
                                              factor));
    }
    if (!sparkle)
    {
        return;
    }
    unsigned sparkle_factor = muted ? 160U : 255U;
    for (unsigned index = 0U; index < WEATHER_BACKGROUND_SPARKLE_COUNT;
            ++index)
    {
        const weather_background_sparkle_t *sparkle_spec =
            &s_sparkles[index];
        const lv_opa_t opacity =
            _weather_background_scale_opa(sparkle_spec->opacity,
                                          sparkle_factor);
        _weather_background_draw_rect(layer, origin, sparkle_spec->x,
                                      sparkle_spec->y + 5, 12, 2, 1, celestial,
                                      opacity);
        _weather_background_draw_rect(layer, origin, sparkle_spec->x + 5,
                                      sparkle_spec->y, 2, 12, 1, celestial,
                                      opacity);
    }
}

static void _weather_background_draw_fog(lv_layer_t *layer,
        const lv_area_t *origin, int32_t width, uint32_t body,
        uint32_t crown, bool muted)
{
    const lv_opa_t opacities[WEATHER_BACKGROUND_FOG_COUNT] =
    {
        (lv_opa_t)(muted ? 36 : 64),
        (lv_opa_t)(muted ? 28 : 50),
        (lv_opa_t)(muted ? 20 : 38),
    };
    const uint32_t colors[WEATHER_BACKGROUND_FOG_COUNT] =
    {
        crown, body, crown,
    };
    for (unsigned index = 0U; index < WEATHER_BACKGROUND_FOG_COUNT; ++index)
    {
        const weather_background_fog_t *fog = &s_fog[index];
        const int32_t fog_width = width * fog->width_percent / 100;
        const int32_t x = fog->align_right ? width + fog->x - fog_width :
                          fog->x;
        _weather_background_draw_rect(layer, origin, x, fog->y, fog_width,
                                      fog->height, fog->radius, colors[index],
                                      opacities[index]);
    }
}

static void _weather_background_draw_streak(lv_layer_t *layer,
        const lv_area_t *origin, unsigned index, int32_t width,
        int32_t height, uint32_t color, lv_opa_t opacity)
{
    if (index >= WEATHER_BACKGROUND_PARTICLE_COUNT)
    {
        return;
    }
    _weather_background_draw_rect(layer, origin, s_particle_x[index],
                                  s_particle_y[index], width, height,
                                  width / 2, color, opacity);
}

static void _weather_background_draw_dot(lv_layer_t *layer,
        const lv_area_t *origin, unsigned index, int32_t size,
        uint32_t color, lv_opa_t opacity)
{
    if (index >= WEATHER_BACKGROUND_PARTICLE_COUNT)
    {
        return;
    }
    _weather_background_draw_rect(layer, origin, s_particle_x[index],
                                  s_particle_y[index], size, size,
                                  LV_RADIUS_CIRCLE, color, opacity);
}

static void _weather_background_draw_rain(lv_layer_t *layer,
        const lv_area_t *origin, uint32_t color, lv_opa_t opacity,
        int32_t width, const int32_t heights[WEATHER_BACKGROUND_PARTICLE_COUNT])
{
    for (unsigned index = 0U; index < WEATHER_BACKGROUND_PARTICLE_COUNT;
            ++index)
    {
        _weather_background_draw_streak(layer, origin, index, width,
                                        heights[index], color, opacity);
    }
}

static void _weather_background_draw_flakes(lv_layer_t *layer,
        const lv_area_t *origin, uint32_t color, lv_opa_t opacity,
        const int32_t sizes[WEATHER_BACKGROUND_PARTICLE_COUNT])
{
    for (unsigned index = 0U; index < WEATHER_BACKGROUND_PARTICLE_COUNT;
            ++index)
    {
        _weather_background_draw_dot(layer, origin, index, sizes[index],
                                     color, opacity);
    }
}

static void _weather_background_draw_motifs(lv_event_t *event)
{
    weather_background_t *background = lv_event_get_user_data(event);
    if (background == NULL || !background->valid ||
            background->motif_layer == NULL)
    {
        return;
    }
    weather_background_paint_t paint;
    if (!_weather_background_paint(&background->selection, &paint))
    {
        return;
    }
    const weather_sky_selection_t *selection = &background->selection;
    const weather_palette_t *palette =
        weather_theme_palette(selection->family, selection->phase);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t origin;
    lv_obj_get_coords(background->motif_layer, &origin);
    const int32_t width = lv_area_get_width(&origin);
    const int32_t height = lv_area_get_height(&origin);

    const uint32_t horizon_color =
        _weather_background_mix(palette->sky_low, palette->celestial,
                                WEATHER_SKY_HORIZON_TINT);
    _weather_background_draw_rect(layer, &origin,
                                  (width - WEATHER_BACKGROUND_HORIZON_SIZE) / 2,
                                  height - WEATHER_BACKGROUND_HORIZON_TOP_INSET,
                                  WEATHER_BACKGROUND_HORIZON_SIZE,
                                  WEATHER_BACKGROUND_HORIZON_SIZE,
                                  LV_RADIUS_CIRCLE, horizon_color,
                                  (lv_opa_t)(paint.muted ?
                                          WEATHER_SKY_HORIZON_OPA / 2 :
                                          WEATHER_SKY_HORIZON_OPA));

    const bool night = selection->phase == WEATHER_SKY_PHASE_NIGHT;
    const lv_opa_t particle_opa = (lv_opa_t)(paint.muted ? 120 : 180);
    const bool star_weather = selection->motif == WEATHER_SKY_MOTIF_CLEAR ||
                              selection->motif == WEATHER_SKY_MOTIF_PARTLY ||
                              selection->motif == WEATHER_SKY_MOTIF_CLOUD;
    if (night && star_weather)
    {
        _weather_background_draw_stars(layer, &origin, paint.celestial,
                                       paint.muted,
                                       selection->motif == WEATHER_SKY_MOTIF_CLOUD,
                                       selection->motif != WEATHER_SKY_MOTIF_CLOUD);
    }

    switch (selection->motif)
    {
    case WEATHER_SKY_MOTIF_CLEAR:
        break;
    case WEATHER_SKY_MOTIF_PARTLY:
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        break;
    case WEATHER_SKY_MOTIF_CLOUD:
    case WEATHER_SKY_MOTIF_OVERCAST:
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        break;
    case WEATHER_SKY_MOTIF_DRIZZLE:
    {
        static const int32_t heights[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            8, 12, 9, 14, 8, 12, 7, 11,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_rain(layer, &origin, paint.celestial,
                                      particle_opa, 3, heights);
        break;
    }
    case WEATHER_SKY_MOTIF_RAIN:
    {
        static const int32_t heights[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            14, 22, 16, 26, 18, 24, 12, 20,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_rain(layer, &origin, paint.celestial,
                                      particle_opa, 3, heights);
        break;
    }
    case WEATHER_SKY_MOTIF_HEAVY_RAIN:
    {
        static const int32_t heights[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            24, 32, 22, 36, 26, 34, 20, 30,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_rain(layer, &origin, paint.celestial,
                                      particle_opa, 4, heights);
        break;
    }
    case WEATHER_SKY_MOTIF_FREEZING_RAIN:
    {
        static const int32_t heights[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            16, 0, 20, 0, 14, 0, 18, 0,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        for (unsigned index = 0U; index < WEATHER_BACKGROUND_PARTICLE_COUNT;
                ++index)
        {
            if ((index & 1U) == 0U)
            {
                _weather_background_draw_streak(layer, &origin, index, 3,
                                                heights[index], paint.celestial,
                                                particle_opa);
            }
            else
            {
                _weather_background_draw_dot(layer, &origin, index, 5,
                                             paint.celestial, particle_opa);
            }
        }
        break;
    }
    case WEATHER_SKY_MOTIF_THUNDER:
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        break;
    case WEATHER_SKY_MOTIF_HAIL:
    {
        static const int32_t sizes[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            6, 7, 6, 7, 6, 7, 6, 7,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_flakes(layer, &origin, paint.celestial,
                                        (lv_opa_t)(paint.muted ? 130 : 210),
                                        sizes);
        break;
    }
    case WEATHER_SKY_MOTIF_SNOW:
    {
        static const int32_t sizes[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            6, 4, 7, 5, 6, 4, 7, 5,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_flakes(layer, &origin, paint.celestial,
                                        (lv_opa_t)(paint.muted ? 125 : 205),
                                        sizes);
        break;
    }
    case WEATHER_SKY_MOTIF_HEAVY_SNOW:
    {
        static const int32_t sizes[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            8, 6, 9, 7, 8, 6, 9, 7,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_flakes(layer, &origin, paint.celestial,
                                        (lv_opa_t)(paint.muted ? 140 : 225),
                                        sizes);
        break;
    }
    case WEATHER_SKY_MOTIF_SLEET:
    {
        static const int32_t heights[WEATHER_BACKGROUND_PARTICLE_COUNT] =
        {
            18, 0, 22, 0, 16, 0, 20, 0,
        };
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_b,
                                       paint.motif, paint.motif_hi);
        for (unsigned index = 0U; index < WEATHER_BACKGROUND_PARTICLE_COUNT;
                ++index)
        {
            if ((index & 1U) == 0U)
            {
                _weather_background_draw_streak(layer, &origin, index, 3,
                                                heights[index], paint.celestial,
                                                particle_opa);
            }
            else
            {
                _weather_background_draw_dot(layer, &origin, index, 6,
                                             paint.celestial, particle_opa);
            }
        }
        break;
    }
    case WEATHER_SKY_MOTIF_FOG:
    case WEATHER_SKY_MOTIF_HAZE:
        _weather_background_draw_cloud(layer, &origin, width, s_cloud_a,
                                       paint.motif, paint.motif_hi);
        _weather_background_draw_fog(layer, &origin, width, paint.motif,
                                     paint.motif_hi, paint.muted);
        break;
    case WEATHER_SKY_MOTIF_NONE:
    default:
        break;
    }
}

static void _weather_background_free_cache(weather_background_t *background)
{
    heap_caps_free(background->cache.data);
    background->cache = (lv_draw_buf_t)
    {
        0
    };
}

static bool _weather_background_prepare_cache(weather_background_t *background)
{
    const uint32_t width = background->width;
    const uint32_t height = background->height;
    if (background->cache.data != NULL)
    {
        if (background->cache.header.w == width && background->cache.header.h == height)
        {
            return true;
        }
        _weather_background_free_cache(background);
    }
    const uint32_t stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB565);
    if (!stride || height > UINT32_MAX / stride)
    {
        return false;
    }
    const uint32_t bytes = stride * height;
    void *pixels = heap_caps_aligned_calloc(LV_DRAW_BUF_ALIGN, 1U, bytes,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (pixels == NULL)
    {
        return false;
    }
    if (lv_draw_buf_init(&background->cache, width, height, LV_COLOR_FORMAT_RGB565,
                         stride, pixels, bytes) != LV_RESULT_OK)
    {
        heap_caps_free(pixels);
        return false;
    }
    return true;
}

void weather_background_create(weather_background_t *background,
                               lv_obj_t *page_root)
{
    if (background == NULL)
    {
        return;
    }
    *background = (weather_background_t)
    {
        0
    };
    if (page_root == NULL)
    {
        return;
    }

    background->root = _weather_background_object(page_root);
    if (background->root == NULL)
    {
        return;
    }
    lv_obj_set_size(background->root, LV_PCT(100), LV_PCT(100));
    lv_obj_align(background->root, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_ignore_layout(background->root, true);
    lv_obj_set_style_bg_opa(background->root, LV_OPA_TRANSP, 0);

    background->sky_image = lv_image_create(background->root);
    if (background->sky_image != NULL)
    {
        lv_obj_remove_style_all(background->sky_image);
        app_ui_make_passive(background->sky_image, false);
        lv_obj_set_style_image_opa(background->sky_image, LV_OPA_COVER, 0);
        lv_obj_set_size(background->sky_image, LV_PCT(100), LV_PCT(100));
        lv_obj_align(background->sky_image, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_set_ignore_layout(background->sky_image, true);
        lv_image_set_inner_align(background->sky_image, LV_IMAGE_ALIGN_TILE);
    }

    background->motif_layer = _weather_background_object(background->root);
    if (background->motif_layer != NULL)
    {
        lv_obj_set_size(background->motif_layer, LV_PCT(100), LV_PCT(100));
        lv_obj_align(background->motif_layer, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_set_ignore_layout(background->motif_layer, true);
        lv_obj_set_style_bg_opa(background->motif_layer, LV_OPA_TRANSP, 0);
        lv_obj_add_event_cb(background->motif_layer,
                            _weather_background_draw_motifs, LV_EVENT_DRAW_MAIN,
                            background);
    }

    background->bolt = lv_label_create(background->root);
    if (background->bolt != NULL)
    {
        lv_obj_remove_style_all(background->bolt);
        app_ui_make_passive(background->bolt, false);
        lv_obj_set_style_text_font(background->bolt, LV_FONT_DEFAULT, 0);
        lv_label_set_text(background->bolt, LV_SYMBOL_CHARGE);
        lv_obj_align(background->bolt, LV_ALIGN_TOP_RIGHT, -82, 140);
        lv_obj_set_hidden(background->bolt, true);
    }
}

void weather_background_apply(weather_background_t *background,
                              const weather_sky_selection_t *selection)
{
    if (background == NULL || selection == NULL || background->root == NULL)
    {
        return;
    }

    lv_obj_update_layout(background->root);
    background->width = lv_obj_get_width(background->root);
    background->height = lv_obj_get_height(background->root);
    if (background->width <= 0 || background->height <= 0)
    {
        return;
    }
    background->selection = *selection;
    background->valid = true;
    weather_background_paint_t paint;
    const bool visible = _weather_background_paint(selection, &paint);
    if (background->bolt != NULL)
    {
        if (visible && selection->motif == WEATHER_SKY_MOTIF_THUNDER)
        {
            lv_obj_set_style_text_color(background->bolt,
                                        lv_color_hex(paint.celestial), 0);
            lv_obj_set_style_text_opa(background->bolt,
                                      (lv_opa_t)(paint.muted ? 160 : 245), 0);
            lv_obj_set_hidden(background->bolt, false);
        }
        else
        {
            lv_obj_set_hidden(background->bolt, true);
        }
    }

    if (background->motif_layer != NULL)
    {
        lv_obj_set_hidden(background->motif_layer, !visible);
    }
    const weather_palette_t *palette = weather_theme_palette(selection->family, selection->phase);
    lv_obj_set_style_bg_color(background->root, lv_color_hex(palette->sky_mid), 0);
    lv_obj_set_style_bg_opa(background->root, LV_OPA_COVER, 0);
    if (background->sky_image == NULL)
    {
        return;
    }
    lv_image_set_src(background->sky_image, NULL);
    if (_weather_background_prepare_cache(background))
    {
        if (_weather_background_update_sky(background, WEATHER_SKY_PATTERN_WIDTH) &&
                lv_snapshot_take_to_draw_buf(background->root, LV_COLOR_FORMAT_RGB565,
                                             &background->cache) == LV_RESULT_OK)
        {
            lv_image_set_src(background->sky_image, &background->cache);
            lv_image_set_inner_align(background->sky_image, LV_IMAGE_ALIGN_TOP_LEFT);
            if (background->motif_layer != NULL)
            {
                lv_obj_set_hidden(background->motif_layer, true);
            }
            if (background->bolt != NULL)
            {
                lv_obj_set_hidden(background->bolt, true);
            }
            return;
        }
        lv_image_set_src(background->sky_image, NULL);
        _weather_background_free_cache(background);
    }
    if (!_weather_background_update_sky(background, WEATHER_SKY_FALLBACK_WIDTH))
    {
        background->valid = false;
        if (background->bolt != NULL)
        {
            lv_obj_set_hidden(background->bolt, true);
        }
    }
    lv_obj_invalidate(background->root);
}

void weather_background_destroy(weather_background_t *background)
{
    if (background == NULL)
    {
        return;
    }
    if (background->sky_image != NULL)
    {
        lv_image_set_src(background->sky_image, NULL);
    }
    _weather_background_free_cache(background);
    lv_free(background->sky_pixels);
    memset(background, 0, sizeof(*background));
}
