#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "weather_background.h"
#include "weather_theme.h"

typedef struct
{
    uint16_t code;
    weather_sky_family_t family;
    weather_sky_motif_t motif;
} weather_mapping_case_t;

static const weather_mapping_case_t s_mappings[] =
{
    { 900U, WEATHER_SKY_FAMILY_HOT, WEATHER_SKY_MOTIF_CLEAR },
    { 901U, WEATHER_SKY_FAMILY_COLD, WEATHER_SKY_MOTIF_CLEAR },
    { 101U, WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_MOTIF_CLOUD },
    { 151U, WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_MOTIF_CLOUD },
    { 104U, WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_MOTIF_OVERCAST },
    { 305U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_DRIZZLE },
    { 309U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_DRIZZLE },
    { 300U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_RAIN },
    { 301U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_RAIN },
    { 306U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_RAIN },
    { 399U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_RAIN },
    { 307U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_HEAVY_RAIN },
    { 308U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_HEAVY_RAIN },
    { 310U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_HEAVY_RAIN },
    { 311U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_HEAVY_RAIN },
    { 312U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_HEAVY_RAIN },
    { 350U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_FREEZING_RAIN },
    { 351U, WEATHER_SKY_FAMILY_RAIN, WEATHER_SKY_MOTIF_FREEZING_RAIN },
    { 302U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_THUNDER },
    { 303U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_THUNDER },
    { 313U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_THUNDER },
    { 314U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_THUNDER },
    { 315U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_THUNDER },
    { 316U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_THUNDER },
    { 304U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_HAIL },
    { 317U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_HAIL },
    { 318U, WEATHER_SKY_FAMILY_THUNDER, WEATHER_SKY_MOTIF_HAIL },
    { 400U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_SNOW },
    { 405U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_SNOW },
    { 499U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_SNOW },
    { 401U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_HEAVY_SNOW },
    { 402U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_HEAVY_SNOW },
    { 403U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_HEAVY_SNOW },
    { 406U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_HEAVY_SNOW },
    { 404U, WEATHER_SKY_FAMILY_SNOW, WEATHER_SKY_MOTIF_SLEET },
    { 500U, WEATHER_SKY_FAMILY_HAZE, WEATHER_SKY_MOTIF_FOG },
    { 501U, WEATHER_SKY_FAMILY_HAZE, WEATHER_SKY_MOTIF_FOG },
    { 0U, WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_MOTIF_NONE },
    { 42U, WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_MOTIF_NONE },
    { 516U, WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_MOTIF_NONE },
    { 999U, WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_MOTIF_NONE },
};

static const char *const s_family_names[WEATHER_SKY_FAMILY_COUNT] =
{
    "clear", "hot", "cold", "partly", "cloud",
    "rain", "thunder", "snow", "haze", "unknown",
};

static uint16_t s_pixels[WEATHER_SKY_PIXELS];
static uint16_t s_reference[WEATHER_SKY_PIXELS];
static int s_failures;

static void _expect_resolved(uint16_t code, bool current_available,
                             bool previous_location, bool stale_or_expired,
                             int local_hour, bool local_time_valid,
                             weather_sky_family_t family,
                             weather_sky_phase_t phase,
                             weather_sky_motif_t motif,
                             weather_sky_quality_t quality)
{
    weather_sky_selection_t selection;
    weather_theme_resolve(code, current_available, previous_location,
                          stale_or_expired, local_hour, local_time_valid,
                          &selection);
    assert(selection.family == family);
    assert(selection.phase == phase);
    assert(selection.motif == motif);
    assert(selection.quality == quality);
}

static double _channel_luma(uint32_t value)
{
    const double scaled = (double)value / 255.0;
    return scaled <= 0.04045 ? scaled / 12.92 :
           pow((scaled + 0.055) / 1.055, 2.4);
}

static double _luma(uint32_t rgb)
{
    return 0.2126 * _channel_luma((rgb >> 16) & 0xFFU) +
           0.7152 * _channel_luma((rgb >> 8) & 0xFFU) +
           0.0722 * _channel_luma(rgb & 0xFFU);
}

static double _contrast(uint32_t a, uint32_t b)
{
    const double la = _luma(a);
    const double lb = _luma(b);
    const double hi = la > lb ? la : lb;
    const double lo = la > lb ? lb : la;
    return (hi + 0.05) / (lo + 0.05);
}

static void _expect_contrast(const char *family, const char *phase,
                             const char *role, const char *ink,
                             uint32_t foreground, uint32_t background,
                             double floor)
{
    const double ratio = _contrast(foreground, background);
    if (ratio < floor)
    {
        printf("FAIL %s/%s %s/%s %.2f:1 below %.1f:1\n",
               family, phase, role, ink, ratio, floor);
        ++s_failures;
    }
}

static void _check_resolver(void)
{
    for (size_t index = 0U;
            index < sizeof(s_mappings) / sizeof(s_mappings[0]); ++index)
    {
        const weather_mapping_case_t *entry = &s_mappings[index];
        _expect_resolved(entry->code, true, false, false, 12, true,
                         entry->family, WEATHER_SKY_PHASE_DAY, entry->motif,
                         WEATHER_SKY_QUALITY_FRESH);
        _expect_resolved(entry->code, true, false, false, 5, true,
                         entry->family, WEATHER_SKY_PHASE_NIGHT, entry->motif,
                         WEATHER_SKY_QUALITY_FRESH);
    }

    for (uint16_t code = 502U; code <= 515U; ++code)
    {
        _expect_resolved(code, true, false, false, 12, true,
                         WEATHER_SKY_FAMILY_HAZE, WEATHER_SKY_PHASE_DAY,
                         WEATHER_SKY_MOTIF_HAZE, WEATHER_SKY_QUALITY_FRESH);
        _expect_resolved(code, true, false, false, 5, true,
                         WEATHER_SKY_FAMILY_HAZE, WEATHER_SKY_PHASE_NIGHT,
                         WEATHER_SKY_MOTIF_HAZE, WEATHER_SKY_QUALITY_FRESH);
    }

    _expect_resolved(100U, true, false, false, 23, true,
                     WEATHER_SKY_FAMILY_CLEAR, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_CLEAR, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(100U, true, false, false, 12, false,
                     WEATHER_SKY_FAMILY_CLEAR, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_CLEAR, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(150U, true, false, false, 12, true,
                     WEATHER_SKY_FAMILY_CLEAR, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_CLEAR, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(102U, true, false, false, 23, true,
                     WEATHER_SKY_FAMILY_PARTLY, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_PARTLY, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(103U, true, false, false, 23, true,
                     WEATHER_SKY_FAMILY_PARTLY, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_PARTLY, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(152U, true, false, false, 12, true,
                     WEATHER_SKY_FAMILY_PARTLY, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_PARTLY, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(153U, true, false, false, 12, true,
                     WEATHER_SKY_FAMILY_PARTLY, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_PARTLY, WEATHER_SKY_QUALITY_FRESH);

    _expect_resolved(104U, true, false, false, 5, true,
                     WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_OVERCAST, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(104U, true, false, false, 6, true,
                     WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_OVERCAST, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(104U, true, false, false, 17, true,
                     WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_OVERCAST, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(104U, true, false, false, 18, true,
                     WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_OVERCAST, WEATHER_SKY_QUALITY_FRESH);
    _expect_resolved(104U, true, false, false, 12, false,
                     WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_OVERCAST, WEATHER_SKY_QUALITY_FRESH);

    _expect_resolved(100U, true, true, false, 12, true,
                     WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_NONE, WEATHER_SKY_QUALITY_PREVIOUS);
    _expect_resolved(150U, false, true, false, 12, true,
                     WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_NONE, WEATHER_SKY_QUALITY_PREVIOUS);
    _expect_resolved(100U, true, true, false, 12, false,
                     WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_NONE, WEATHER_SKY_QUALITY_PREVIOUS);

    _expect_resolved(100U, false, false, false, 12, true,
                     WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_NONE,
                     WEATHER_SKY_QUALITY_UNAVAILABLE);
    _expect_resolved(100U, false, false, false, 5, true,
                     WEATHER_SKY_FAMILY_UNKNOWN, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_NONE,
                     WEATHER_SKY_QUALITY_UNAVAILABLE);

    _expect_resolved(104U, true, false, true, 12, true,
                     WEATHER_SKY_FAMILY_CLOUD, WEATHER_SKY_PHASE_DAY,
                     WEATHER_SKY_MOTIF_OVERCAST, WEATHER_SKY_QUALITY_MUTED);
    _expect_resolved(150U, true, false, true, 12, true,
                     WEATHER_SKY_FAMILY_CLEAR, WEATHER_SKY_PHASE_NIGHT,
                     WEATHER_SKY_MOTIF_CLEAR, WEATHER_SKY_QUALITY_MUTED);

    weather_theme_resolve(100U, true, false, false, 12, true, NULL);
}

/* Compare text to the brightest RGB565 pixel under its entire footprint. */
static uint32_t _brightest(int left, int right, int top, int bottom)
{
    double peak = -1.0;
    uint32_t color = 0;
    for (int y = top; y < bottom; ++y)
    {
        for (int x = left; x < right; ++x)
        {
            const unsigned sample = s_pixels[y * WEATHER_SKY_WIDTH + x];
            const uint32_t rgb = ((sample >> 11) * 255U / 31U << 16) |
                                 (((sample >> 5) & 63U) * 255U / 63U << 8) |
                                 ((sample & 31U) * 255U / 31U);
            const double luma = _luma(rgb);
            if (luma > peak)
            {
                peak = luma;
                color = rgb;
            }
        }
    }
    return color;
}

static void _check_scene_contrast(const weather_sky_selection_t *sky)
{
    const char *family = s_family_names[sky->family];
    const char *phase = sky->phase == WEATHER_SKY_PHASE_DAY ? "day" : "night";
    weather_background_paint(sky, true, s_pixels);
    const uint32_t header = _brightest(0, WEATHER_SKY_WIDTH, 0, 27);
    _expect_contrast(family, phase, "header", "warning", WEATHER_COLOR_WARNING, header, 4.5);
    _expect_contrast(family, phase, "header", "accent", WEATHER_COLOR_RAIN, header, 4.5);
    /* Centered two-line date and the moving refresh hint on both portrait panels. */
    _expect_contrast(family, phase, "header", "offline", WEATHER_COLOR_SUN,
                     _brightest(38, 74, 13, 34), 4.5);
    _expect_contrast(family, phase, "refresh", "hint", WEATHER_COLOR_TEXT,
                     _brightest(38, 74, 22, 50), 4.5);
    _expect_contrast(family, phase, "observation", "temperature", WEATHER_COLOR_TEXT,
                     _brightest(0, 64, 21, 80), 4.5);
    _expect_contrast(family, phase, "observation", "range", WEATHER_COLOR_TEXT,
                     _brightest(0, WEATHER_SKY_WIDTH, 56, 102), 4.5);
    weather_background_paint(sky, false, s_pixels);
    const uint32_t detail = _brightest(0, WEATHER_SKY_WIDTH, 0, WEATHER_SKY_HEIGHT);
    _expect_contrast(family, phase, "details", "warning", WEATHER_COLOR_WARNING, detail, 4.5);
    _expect_contrast(family, phase, "details", "accent", WEATHER_COLOR_RAIN, detail, 4.5);
}

static void _check_palettes(void)
{
    const uint16_t codes[] =
    {
        100, 150, 900, 901, 102, 152, 101, 104, 305, 306, 312, 350,
        302, 304, 400, 401, 404, 501, 502, 999
    };
    for (size_t index = 0; index < sizeof(codes) / sizeof(codes[0]); ++index)
    {
        for (int hour = 5; hour <= 17; hour += 12)
        {
            weather_sky_selection_t sky;
            weather_theme_resolve(codes[index], true, false, false, hour, true, &sky);
            _check_scene_contrast(&sky);
            sky.quality = WEATHER_SKY_QUALITY_MUTED;
            _check_scene_contrast(&sky);
        }
    }

    /* A scrolling panel may cross the white center of the sun. */
    uint32_t panel = 0U;
    for (unsigned shift = 0; shift <= 16; shift += 8)
    {
        const unsigned channel = (WEATHER_COLOR_SURFACE >> shift) & 255U;
        panel |= (255U - (255U - channel) * WEATHER_PANEL_OPA / 255U) << shift;
    }
    const uint32_t surfaces[] = {panel, WEATHER_COLOR_SURFACE_HI, WEATHER_COLOR_BACKGROUND};
    for (size_t i = 0; i < sizeof(surfaces) / sizeof(surfaces[0]); ++i)
    {
        _expect_contrast("panel", "any", "text", "secondary", WEATHER_COLOR_MUTED, surfaces[i], 4.5);
        _expect_contrast("panel", "any", "text", "accent", WEATHER_COLOR_RAIN, surfaces[i], 4.5);
        _expect_contrast("panel", "any", "text", "warning", WEATHER_COLOR_SUN, surfaces[i], 4.5);
    }
}

static void _check_scene_changes(void)
{
    weather_sky_selection_t sky;
    weather_theme_resolve(101, true, false, false, 12, true, &sky);
    weather_background_paint(&sky, true, s_reference);
    weather_background_paint(&sky, true, s_pixels);
    assert(memcmp(s_reference, s_pixels, sizeof(s_pixels)) == 0);
    weather_background_paint(&sky, false, s_pixels);
    assert(memcmp(s_reference, s_pixels, sizeof(s_pixels)) != 0);

    weather_theme_resolve(101, true, false, false, 18, true, &sky);
    weather_background_paint(&sky, true, s_pixels);
    assert(memcmp(s_reference, s_pixels, sizeof(s_pixels)) != 0);
    weather_theme_resolve(101, true, false, true, 12, true, &sky);
    weather_background_paint(&sky, true, s_pixels);
    assert(memcmp(s_reference, s_pixels, sizeof(s_pixels)) != 0);

    weather_theme_resolve(100, true, true, false, 12, true, &sky);
    weather_background_paint(&sky, true, s_reference);
    weather_theme_resolve(150, false, false, false, 12, true, &sky);
    weather_background_paint(&sky, true, s_pixels);
    assert(memcmp(s_reference, s_pixels, sizeof(s_pixels)) == 0);

    const uint16_t changes[][2] = {{305, 307}, {400, 402}, {500, 502}, {100, 102}};
    for (size_t i = 0; i < sizeof(changes) / sizeof(changes[0]); ++i)
    {
        weather_theme_resolve(changes[i][0], true, false, false, 12, true, &sky);
        weather_background_paint(&sky, true, s_reference);
        weather_theme_resolve(changes[i][1], true, false, false, 12, true, &sky);
        weather_background_paint(&sky, true, s_pixels);
        assert(memcmp(s_reference, s_pixels, sizeof(s_pixels)) != 0);
    }
}

static unsigned _stripe_level(unsigned position, unsigned peak)
{
    const unsigned weight = ((position % 65536U) + 1024U) / 2048U;
    return peak * ((position / 65536U) % 2U ? 32U - weight : weight) / 32U;
}

static void _check_cover(int width, int height, unsigned scale, int left, int top, bool swapped)
{
    assert(weather_background_can_expand(width, height));
    uint16_t *pixels = malloc(width * height * sizeof(*pixels));
    assert(pixels != NULL);
    /* Red columns and green rows make both filter axes independently
     * observable. Blue stays constant across the in-place expansion. */
    for (int y = 0; y < WEATHER_SKY_HEIGHT; ++y)
    {
        for (int x = 0; x < WEATHER_SKY_WIDTH; ++x)
        {
            pixels[y * WEATHER_SKY_WIDTH + x] = (x % 2 ? 0xF800 : 0) | (y % 2 ? 0x07E0 : 0) | 21;
        }
    }
    weather_background_expand(pixels, width, height, swapped);
    const unsigned step = (1U << 24) / scale;
    for (int y = 0; y < height; ++y)
    {
        const unsigned green = _stripe_level((top + y) * step, 63U);
        for (int x = 0; x < width; ++x)
        {
            const unsigned red = _stripe_level((left + x) * step, 31U);
            const uint16_t color = (red << 11) | (green << 5) | 21U;
            const uint16_t expected = swapped ? (uint16_t)((color << 8) | (color >> 8)) : color;
            assert(pixels[y * width + x] == expected);
        }
    }
    free(pixels);
}

int main(void)
{
    _check_resolver();
    _check_palettes();
    _check_scene_changes();
    /* LVGL's 103% cover scale and crop on the S3 and P4 panels. */
    _check_cover(368, 448, 866U, 5, 19, true);
    _check_cover(320, 480, 878U, 31, 7, false);
    assert(!weather_background_can_expand(WEATHER_SKY_WIDTH, WEATHER_SKY_HEIGHT));
    if (s_failures != 0)
    {
        printf("weather_theme_test: %d failures\n", s_failures);
        return 1;
    }
    printf("weather_theme_test: background, contrast and resolver OK\n");
    return 0;
}
