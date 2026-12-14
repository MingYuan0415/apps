#include "weather_theme.h"

#include <stddef.h>

#define SKY_SCRIM          0x050D18U
#define SKY_PANEL_PRESSED  0x172233U
#define SKY_HERO_INK       0xFFFFFFU
#define SKY_SOFT_INK       0xF2EEFFU

#define PALETTE(top_day, mid_day, low_day, celestial_day, motif_day, \
                motif_hi_day, top_night, mid_night, low_night, \
                celestial_night, motif_night, motif_hi_night) \
    { \
        { top_day, mid_day, low_day, celestial_day, motif_day, \
          motif_hi_day, SKY_SCRIM, SKY_PANEL_PRESSED, SKY_HERO_INK, \
          SKY_SOFT_INK }, \
        { top_night, mid_night, low_night, celestial_night, motif_night, \
          motif_hi_night, SKY_SCRIM, SKY_PANEL_PRESSED, SKY_HERO_INK, \
          SKY_SOFT_INK } \
    }

static const weather_palette_t
s_palettes[WEATHER_SKY_FAMILY_COUNT][WEATHER_SKY_PHASE_NIGHT + 1] =
{
    [WEATHER_SKY_FAMILY_CLEAR] = PALETTE(
        0x0A3266U, 0x136394U, 0x19718FU, 0xFFD98AU, 0x4E7F9CU, 0x7FA9BEU,
        0x050A1DU, 0x0B2147U, 0x143C66U, 0xF4F1FFU, 0x2F4768U, 0x506D92U),
    [WEATHER_SKY_FAMILY_HOT] = PALETTE(
        0x3A1F15U, 0x7A3A1EU, 0x9C5526U, 0xFFC47AU, 0x9E5A3CU, 0xC98A66U,
        0x1C0D0BU, 0x3D1C17U, 0x5A2B20U, 0xFFB575U, 0x6E3C35U, 0x9B5E4EU),
    [WEATHER_SKY_FAMILY_COLD] = PALETTE(
        0x0E3355U, 0x1B638AU, 0x1E718BU, 0xD9F6FFU, 0x4E7E96U, 0x7FAABEU,
        0x061420U, 0x0D2B42U, 0x174760U, 0xD2F1FFU, 0x324F68U, 0x54758FU),
    [WEATHER_SKY_FAMILY_PARTLY] = PALETTE(
        0x0F365AU, 0x1B6588U, 0x1F7188U, 0xFFE29AU, 0x4D879BU, 0x7AA8B8U,
        0x060A1DU, 0x111F42U, 0x1C3A61U, 0xE9ECFFU, 0x2A4268U, 0x486791U),
    [WEATHER_SKY_FAMILY_CLOUD] = PALETTE(
        0x1C3A4EU, 0x2F5B73U, 0x356D83U, 0xFFE7BDU, 0x4E6E7EU, 0x7C98A5U,
        0x0A121DU, 0x182839U, 0x233F52U, 0xDDE7FFU, 0x283F54U, 0x465F78U),
    [WEATHER_SKY_FAMILY_RAIN] = PALETTE(
        0x0B2C40U, 0x164F67U, 0x1F6A80U, 0xBDEAF5U, 0x3B6377U, 0x6790A1U,
        0x05131EU, 0x0B2A39U, 0x143B4CU, 0xAFE0F0U, 0x233F54U, 0x426378U),
    [WEATHER_SKY_FAMILY_THUNDER] = PALETTE(
        0x1B1839U, 0x322B60U, 0x48407EU, 0xFFE28AU, 0x504A7CU, 0x7D76ABU,
        0x0B081CU, 0x191333U, 0x2A214EU, 0xFFE79AU, 0x342C5CU, 0x574D87U),
    [WEATHER_SKY_FAMILY_SNOW] = PALETTE(
        0x153A55U, 0x2A6682U, 0x2B6B7DU, 0xF2FAFFU, 0x5B8095U, 0x84A6B6U,
        0x071421U, 0x102A41U, 0x1A405AU, 0xEBF5FFU, 0x36546EU, 0x5F7F99U),
    [WEATHER_SKY_FAMILY_HAZE] = PALETTE(
        0x3A3025U, 0x604C35U, 0x806742U, 0xF5D08CU, 0x8A7053U, 0xB39972U,
        0x16120EU, 0x2A2119U, 0x403225U, 0xE7BE80U, 0x5C4B3AU, 0x826C54U),
    [WEATHER_SKY_FAMILY_UNKNOWN] = PALETTE(
        0x192B38U, 0x2B4859U, 0x3B6675U, 0xD6E3EAU, 0x476571U, 0x708F9CU,
        0x091118U, 0x12232EU, 0x1B3542U, 0xC1D3DFU, 0x2A434FU, 0x4A6674U),
};

static void _weather_theme_set_mapped(weather_sky_selection_t *selection,
                                      weather_sky_family_t family,
                                      weather_sky_motif_t motif,
                                      weather_sky_phase_t phase,
                                      weather_sky_quality_t quality)
{
    selection->family = family;
    selection->phase = phase;
    selection->motif = motif;
    selection->quality = quality;
}

const weather_palette_t *weather_theme_palette(weather_sky_family_t family,
        weather_sky_phase_t phase)
{
    if ((unsigned)family >= WEATHER_SKY_FAMILY_COUNT)
    {
        family = WEATHER_SKY_FAMILY_UNKNOWN;
    }
    if (phase != WEATHER_SKY_PHASE_NIGHT)
    {
        phase = WEATHER_SKY_PHASE_DAY;
    }
    return &s_palettes[family][phase];
}

static uint32_t _weather_theme_mix(uint32_t from, uint32_t to,
                                   unsigned step, unsigned steps)
{
    uint32_t result = 0U;
    for (unsigned shift = 0U; shift <= 16U; shift += 8U)
    {
        const uint32_t a = (from >> shift) & 0xFFU;
        const uint32_t b = (to >> shift) & 0xFFU;
        const uint32_t mixed = (a * (steps - step) + b * step +
                                steps / 2U) / steps;
        result |= mixed << shift;
    }
    return result;
}

uint32_t weather_theme_sky_row(const weather_palette_t *palette,
                               uint32_t row, uint32_t rows)
{
    if (palette == NULL || rows == 0U)
    {
        return 0U;
    }
    if (row >= rows)
    {
        row = rows - 1U;
    }
    if (rows == 1U)
    {
        return palette->sky_top;
    }
    const uint32_t middle = (rows - 1U) / 2U;
    if (row <= middle)
    {
        if (row == 0U)
        {
            return palette->sky_top;
        }
        if (row == middle)
        {
            return palette->sky_mid;
        }
        return _weather_theme_mix(palette->sky_top, palette->sky_mid,
                                  row, middle);
    }
    if (row == rows - 1U)
    {
        return palette->sky_low;
    }
    return _weather_theme_mix(palette->sky_mid, palette->sky_low,
                              row - middle, rows - 1U - middle);
}

void weather_theme_resolve(uint16_t condition_code,
                           bool current_available,
                           bool previous_location,
                           bool stale_or_expired,
                           int local_hour,
                           bool local_time_valid,
                           weather_sky_selection_t *out)
{
    if (out == NULL)
    {
        return;
    }

    const weather_sky_phase_t phase = local_time_valid &&
                                      local_hour >= 6 && local_hour < 18 ?
                                      WEATHER_SKY_PHASE_DAY :
                                      WEATHER_SKY_PHASE_NIGHT;
    if (previous_location)
    {
        _weather_theme_set_mapped(out, WEATHER_SKY_FAMILY_UNKNOWN,
                                  WEATHER_SKY_MOTIF_NONE, phase,
                                  WEATHER_SKY_QUALITY_PREVIOUS);
        return;
    }
    if (!current_available)
    {
        _weather_theme_set_mapped(out, WEATHER_SKY_FAMILY_UNKNOWN,
                                  WEATHER_SKY_MOTIF_NONE, phase,
                                  WEATHER_SKY_QUALITY_UNAVAILABLE);
        return;
    }

    const weather_sky_quality_t quality = stale_or_expired ?
                                          WEATHER_SKY_QUALITY_MUTED :
                                          WEATHER_SKY_QUALITY_FRESH;
    weather_sky_family_t family = WEATHER_SKY_FAMILY_UNKNOWN;
    weather_sky_phase_t selected_phase = phase;
    weather_sky_motif_t motif = WEATHER_SKY_MOTIF_NONE;

    switch (condition_code)
    {
    case 100:
        family = WEATHER_SKY_FAMILY_CLEAR;
        motif = WEATHER_SKY_MOTIF_CLEAR;
        selected_phase = WEATHER_SKY_PHASE_DAY;
        break;
    case 150:
        family = WEATHER_SKY_FAMILY_CLEAR;
        motif = WEATHER_SKY_MOTIF_CLEAR;
        selected_phase = WEATHER_SKY_PHASE_NIGHT;
        break;
    case 102:
    case 103:
        family = WEATHER_SKY_FAMILY_PARTLY;
        motif = WEATHER_SKY_MOTIF_PARTLY;
        selected_phase = WEATHER_SKY_PHASE_DAY;
        break;
    case 152:
    case 153:
        family = WEATHER_SKY_FAMILY_PARTLY;
        motif = WEATHER_SKY_MOTIF_PARTLY;
        selected_phase = WEATHER_SKY_PHASE_NIGHT;
        break;
    case 900:
        family = WEATHER_SKY_FAMILY_HOT;
        motif = WEATHER_SKY_MOTIF_CLEAR;
        break;
    case 901:
        family = WEATHER_SKY_FAMILY_COLD;
        motif = WEATHER_SKY_MOTIF_CLEAR;
        break;
    case 101:
    case 151:
        family = WEATHER_SKY_FAMILY_CLOUD;
        motif = WEATHER_SKY_MOTIF_CLOUD;
        break;
    case 104:
        family = WEATHER_SKY_FAMILY_CLOUD;
        motif = WEATHER_SKY_MOTIF_OVERCAST;
        break;
    case 305:
    case 309:
        family = WEATHER_SKY_FAMILY_RAIN;
        motif = WEATHER_SKY_MOTIF_DRIZZLE;
        break;
    case 300:
    case 301:
    case 306:
    case 399:
        family = WEATHER_SKY_FAMILY_RAIN;
        motif = WEATHER_SKY_MOTIF_RAIN;
        break;
    case 307:
    case 308:
    case 310:
    case 311:
    case 312:
        family = WEATHER_SKY_FAMILY_RAIN;
        motif = WEATHER_SKY_MOTIF_HEAVY_RAIN;
        break;
    case 350:
    case 351:
        family = WEATHER_SKY_FAMILY_RAIN;
        motif = WEATHER_SKY_MOTIF_FREEZING_RAIN;
        break;
    case 302:
    case 303:
    case 313:
    case 314:
    case 315:
    case 316:
        family = WEATHER_SKY_FAMILY_THUNDER;
        motif = WEATHER_SKY_MOTIF_THUNDER;
        break;
    case 304:
    case 317:
    case 318:
        family = WEATHER_SKY_FAMILY_THUNDER;
        motif = WEATHER_SKY_MOTIF_HAIL;
        break;
    case 400:
    case 405:
    case 499:
        family = WEATHER_SKY_FAMILY_SNOW;
        motif = WEATHER_SKY_MOTIF_SNOW;
        break;
    case 401:
    case 402:
    case 403:
    case 406:
        family = WEATHER_SKY_FAMILY_SNOW;
        motif = WEATHER_SKY_MOTIF_HEAVY_SNOW;
        break;
    case 404:
        family = WEATHER_SKY_FAMILY_SNOW;
        motif = WEATHER_SKY_MOTIF_SLEET;
        break;
    case 500:
    case 501:
        family = WEATHER_SKY_FAMILY_HAZE;
        motif = WEATHER_SKY_MOTIF_FOG;
        break;
    default:
        if (condition_code >= 502U && condition_code <= 515U)
        {
            family = WEATHER_SKY_FAMILY_HAZE;
            motif = WEATHER_SKY_MOTIF_HAZE;
        }
        break;
    }

    _weather_theme_set_mapped(out, family, motif, selected_phase, quality);
}
