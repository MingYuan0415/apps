#include "weather_theme.h"

#include <stddef.h>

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
