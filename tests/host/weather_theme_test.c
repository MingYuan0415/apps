#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "app_theme_colors.h"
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

static const char *const s_theme_names[] =
{
    "INK", "MUTED", "FAINT", "ACCENT", "SUCCESS", "WARNING", "ERROR",
};

static const uint32_t s_theme_colors[] =
{
    APP_THEME_COLOR_INK,
    APP_THEME_COLOR_INK_SOFT,
    APP_THEME_COLOR_INK_FAINT,
    APP_THEME_COLOR_AZURE,
    APP_THEME_COLOR_MINT,
    APP_THEME_COLOR_AMBER,
    APP_THEME_COLOR_CORAL,
};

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

static uint32_t _blend(uint32_t background, uint32_t foreground,
                       unsigned alpha)
{
    uint32_t result = 0U;
    for (unsigned shift = 0U; shift <= 16U; shift += 8U)
    {
        const uint32_t bg = (background >> shift) & 0xFFU;
        const uint32_t fg = (foreground >> shift) & 0xFFU;
        const uint32_t mixed = (fg * alpha + bg * (255U - alpha) + 127U) /
                               255U;
        result |= mixed << shift;
    }
    return result;
}

static uint32_t _tint(uint32_t from, uint32_t to, unsigned amount)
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

static void _check_palettes(void)
{
    for (unsigned family = 0U; family < WEATHER_SKY_FAMILY_COUNT; ++family)
    {
        const char *family_name = s_family_names[family];
        for (unsigned phase_index = 0U;
                phase_index <= WEATHER_SKY_PHASE_NIGHT; ++phase_index)
        {
            const weather_sky_phase_t phase =
                (weather_sky_phase_t)phase_index;
            const char *phase_name = phase == WEATHER_SKY_PHASE_DAY ?
                                     "day" : "night";
            const weather_palette_t *palette =
                weather_theme_palette((weather_sky_family_t)family, phase);
            assert(palette != NULL);
            const uint32_t rows = 448U;
            assert(weather_theme_sky_row(palette, 0U, rows) == palette->sky_top);
            assert(weather_theme_sky_row(palette, (rows - 1U) / 2U, rows) ==
                   palette->sky_mid);
            assert(weather_theme_sky_row(palette, rows - 1U, rows) ==
                   palette->sky_low);

            const unsigned sample_count = 65U;
            uint32_t samples[sample_count];
            for (unsigned sample = 0U; sample < sample_count; ++sample)
            {
                const uint32_t row = sample * (rows - 1U) /
                                     (sample_count - 1U);
                samples[sample] = weather_theme_sky_row(palette, row, rows);
            }

            for (unsigned sample = 0U; sample < sample_count; ++sample)
            {
                _expect_contrast(family_name, phase_name, "band", "hero_ink",
                                 palette->hero_ink, samples[sample], 4.5);
                _expect_contrast(family_name, phase_name, "band",
                                 "sky_soft_ink", palette->sky_soft_ink,
                                 samples[sample], 4.5);
                const uint32_t card = _blend(samples[sample], palette->scrim,
                                             WEATHER_SKY_CARD_OPA);
                for (size_t index = 0U;
                        index < sizeof(s_theme_colors) /
                        sizeof(s_theme_colors[0]); ++index)
                {
                    _expect_contrast(family_name, phase_name, "card",
                                     s_theme_names[index], s_theme_colors[index],
                                     card, 4.5);
                }
                _expect_contrast(family_name, phase_name, "place_card",
                                 "hero_ink", palette->hero_ink, card, 4.5);
                _expect_contrast(family_name, phase_name, "place_card",
                                 "sky_soft_ink", palette->sky_soft_ink,
                                 card, 4.5);
            }

            const unsigned header_samples = 10U;
            for (unsigned sample = 0U; sample < header_samples; ++sample)
            {
                const uint32_t header = _blend(samples[sample], palette->scrim,
                                               WEATHER_SKY_HEADER_OPA);
                for (size_t index = 0U;
                        index < sizeof(s_theme_colors) /
                        sizeof(s_theme_colors[0]); ++index)
                {
                    const double floor = index == 2U ? 4.0 : 4.5;
                    _expect_contrast(family_name, phase_name, "header",
                                     s_theme_names[index],
                                     s_theme_colors[index],
                                     header, floor);
                }
            }
            for (size_t index = 0U;
                    index < sizeof(s_theme_colors) /
                    sizeof(s_theme_colors[0]); ++index)
            {
                _expect_contrast(family_name, phase_name, "panel_pressed",
                                 s_theme_names[index], s_theme_colors[index],
                                 palette->panel_pressed, 4.5);
            }

            const uint32_t horizon_color = _tint(
                                               palette->sky_low, palette->celestial,
                                               WEATHER_SKY_HORIZON_TINT);
            const uint32_t lit_low = _blend(palette->sky_low, horizon_color,
                                            WEATHER_SKY_HORIZON_OPA);
            const uint32_t notice_card = _blend(lit_low, palette->scrim,
                                                WEATHER_SKY_CARD_OPA);
            for (size_t index = 0U;
                    index < sizeof(s_theme_colors) /
                    sizeof(s_theme_colors[0]); ++index)
            {
                _expect_contrast(family_name, phase_name, "notice_card",
                                 s_theme_names[index], s_theme_colors[index],
                                 notice_card, 4.5);
            }

            const uint32_t motif_layers[2] =
            {
                palette->motif, palette->motif_hi,
            };
            for (unsigned layer = 0U; layer < 2U; ++layer)
            {
                const uint32_t summary =
                    _blend(motif_layers[layer], palette->scrim,
                           WEATHER_SKY_SUMMARY_OPA);
                const uint32_t pressed =
                    _blend(motif_layers[layer], palette->panel_pressed,
                           WEATHER_SKY_SUMMARY_PRESSED_OPA);
                const uint32_t place_card =
                    _blend(motif_layers[layer], palette->scrim,
                           WEATHER_SKY_CARD_OPA);
                _expect_contrast(family_name, phase_name, "summary",
                                 "hero_ink", palette->hero_ink, summary, 4.5);
                _expect_contrast(family_name, phase_name, "summary",
                                 "sky_soft_ink", palette->sky_soft_ink,
                                 summary, 4.5);
                _expect_contrast(family_name, phase_name,
                                 "summary_pressed", "hero_ink",
                                 palette->hero_ink, pressed, 4.5);
                _expect_contrast(family_name, phase_name,
                                 "summary_pressed", "sky_soft_ink",
                                 palette->sky_soft_ink, pressed, 4.5);
                _expect_contrast(family_name, phase_name, "place_card",
                                 "sky_soft_ink", palette->sky_soft_ink,
                                 place_card, 4.5);
            }
        }

        const weather_palette_t *day =
            weather_theme_palette((weather_sky_family_t)family,
                                  WEATHER_SKY_PHASE_DAY);
        const weather_palette_t *night =
            weather_theme_palette((weather_sky_family_t)family,
                                  WEATHER_SKY_PHASE_NIGHT);
        if (!(_luma(day->sky_mid) > _luma(night->sky_mid)))
        {
            printf("FAIL %s day sky_mid is not brighter than night\n",
                   family_name);
            ++s_failures;
        }
    }

    const weather_palette_t *unknown =
        weather_theme_palette(WEATHER_SKY_FAMILY_UNKNOWN,
                              WEATHER_SKY_PHASE_DAY);
    assert(weather_theme_palette(WEATHER_SKY_FAMILY_COUNT,
                                 WEATHER_SKY_PHASE_DAY) == unknown);
    assert(weather_theme_palette(WEATHER_SKY_FAMILY_CLEAR,
                                 (weather_sky_phase_t)7) ==
           weather_theme_palette(WEATHER_SKY_FAMILY_CLEAR,
                                 WEATHER_SKY_PHASE_DAY));
    assert(weather_theme_sky_row(NULL, 0U, 448U) == 0U);
    assert(weather_theme_sky_row(unknown, 0U, 0U) == 0U);
    assert(weather_theme_sky_row(unknown, 0U, 448U) == unknown->sky_top);
    assert(weather_theme_sky_row(unknown, 223U, 448U) == unknown->sky_mid);
    assert(weather_theme_sky_row(unknown, 448U, 448U) == unknown->sky_low);
}

int main(void)
{
    _check_resolver();
    _check_palettes();
    if (s_failures != 0)
    {
        printf("weather_theme_test: %d failures\n", s_failures);
        return 1;
    }
    printf("weather_theme_test: palette and resolver OK\n");
    return 0;
}
