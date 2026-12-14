#ifndef __WEATHER_THEME_H__
#define __WEATHER_THEME_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WEATHER_SKY_HEADER_OPA          144
#define WEATHER_SKY_CARD_OPA            196
#define WEATHER_SKY_SUMMARY_OPA         104
#define WEATHER_SKY_SUMMARY_PRESSED_OPA 224
#define WEATHER_SKY_HORIZON_OPA          42
#define WEATHER_SKY_HORIZON_TINT         64U

typedef enum
{
    WEATHER_SKY_FAMILY_CLEAR = 0,
    WEATHER_SKY_FAMILY_HOT,
    WEATHER_SKY_FAMILY_COLD,
    WEATHER_SKY_FAMILY_PARTLY,
    WEATHER_SKY_FAMILY_CLOUD,
    WEATHER_SKY_FAMILY_RAIN,
    WEATHER_SKY_FAMILY_THUNDER,
    WEATHER_SKY_FAMILY_SNOW,
    WEATHER_SKY_FAMILY_HAZE,
    WEATHER_SKY_FAMILY_UNKNOWN,
    WEATHER_SKY_FAMILY_COUNT
} weather_sky_family_t;

typedef enum
{
    WEATHER_SKY_PHASE_DAY = 0,
    WEATHER_SKY_PHASE_NIGHT
} weather_sky_phase_t;

typedef enum
{
    WEATHER_SKY_MOTIF_NONE = 0,
    WEATHER_SKY_MOTIF_CLEAR,
    WEATHER_SKY_MOTIF_PARTLY,
    WEATHER_SKY_MOTIF_CLOUD,
    WEATHER_SKY_MOTIF_OVERCAST,
    WEATHER_SKY_MOTIF_DRIZZLE,
    WEATHER_SKY_MOTIF_RAIN,
    WEATHER_SKY_MOTIF_HEAVY_RAIN,
    WEATHER_SKY_MOTIF_FREEZING_RAIN,
    WEATHER_SKY_MOTIF_THUNDER,
    WEATHER_SKY_MOTIF_HAIL,
    WEATHER_SKY_MOTIF_SNOW,
    WEATHER_SKY_MOTIF_HEAVY_SNOW,
    WEATHER_SKY_MOTIF_SLEET,
    WEATHER_SKY_MOTIF_FOG,
    WEATHER_SKY_MOTIF_HAZE
} weather_sky_motif_t;

typedef enum
{
    WEATHER_SKY_QUALITY_FRESH = 0,
    WEATHER_SKY_QUALITY_MUTED,
    WEATHER_SKY_QUALITY_PREVIOUS,
    WEATHER_SKY_QUALITY_UNAVAILABLE
} weather_sky_quality_t;

/** @brief App-local sky, motif, and surface colors for one weather state. */
typedef struct
{
    uint32_t sky_top;
    uint32_t sky_mid;
    uint32_t sky_low;
    uint32_t celestial;
    uint32_t motif;
    uint32_t motif_hi;
    uint32_t scrim;
    uint32_t panel_pressed;
    uint32_t hero_ink;
    uint32_t sky_soft_ink;
} weather_palette_t;

/** @brief Resolved weather appearance state for the home background. */
typedef struct
{
    weather_sky_family_t family;
    weather_sky_phase_t phase;
    weather_sky_motif_t motif;
    weather_sky_quality_t quality;
} weather_sky_selection_t;

/**
 * @brief Return the static palette for a weather family and phase.
 *
 * Out-of-range families fall back to UNKNOWN; any phase other than NIGHT
 * selects DAY. The returned pointer is never NULL.
 *
 * @param family selects the weather condition family.
 * @param phase selects the day or night palette.
 * @return Static palette owned by the weather theme table.
 */
const weather_palette_t *weather_theme_palette(weather_sky_family_t family,
        weather_sky_phase_t phase);

/**
 * @brief Interpolate one vertical sky color between the palette's anchors.
 *
 * Row zero is sky_top, the middle row is sky_mid, and the last row is sky_low.
 * Out-of-range rows clamp to the nearest endpoint. NULL or rows == 0 returns
 * zero.
 *
 * @param palette selects the weather palette.
 * @param row selects the vertical position.
 * @param rows is the total number of rows in the sky.
 * @return Packed 0xRRGGBB color for the row.
 */
uint32_t weather_theme_sky_row(const weather_palette_t *palette,
                               uint32_t row, uint32_t rows);

/**
 * @brief Resolve condition, data quality, and local hour into one sky state.
 *
 * Explicit day/night condition codes override the local-time phase; other
 * codes trust the local clock. Previous-location and unavailable data use the
 * neutral UNKNOWN family without a motif.
 *
 * @param condition_code is the QWeather condition code.
 * @param current_available is true when current conditions are available.
 * @param previous_location is true when the snapshot is from a prior place.
 * @param stale_or_expired marks otherwise fresh conditions as muted.
 * @param local_hour is the local clock hour, or zero when invalid.
 * @param local_time_valid is true when local_hour came from the local clock.
 * @param out receives the resolved selection; NULL is ignored.
 */
void weather_theme_resolve(uint16_t condition_code,
                           bool current_available,
                           bool previous_location,
                           bool stale_or_expired,
                           int local_hour,
                           bool local_time_valid,
                           weather_sky_selection_t *out);

#ifdef __cplusplus
}
#endif

#endif /* __WEATHER_THEME_H__ */
