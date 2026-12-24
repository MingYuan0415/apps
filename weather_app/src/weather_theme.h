#ifndef __WEATHER_THEME_H__
#define __WEATHER_THEME_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Weather uses cool light ink and translucent panels over its own sky. */
#define WEATHER_PANEL_OPA           180U
#define WEATHER_COLOR_BACKGROUND    0x102441U
#define WEATHER_COLOR_SURFACE       0x081F40U
#define WEATHER_COLOR_SURFACE_HI    0x345582U
#define WEATHER_COLOR_TEXT          0xFFFFFFU
#define WEATHER_COLOR_MUTED         0xCFE3FAU
#define WEATHER_COLOR_SUN           0xFFDC85U
#define WEATHER_COLOR_RAIN          0xAEE5FFU
#define WEATHER_COLOR_WARNING       0xFFDBA8U
#define WEATHER_COLOR_SUCCESS       0xB3EEDBU
#define WEATHER_COLOR_ALERT         0x222B48U
#define WEATHER_COLOR_DIVIDER       0x55799EU
#define WEATHER_COLOR_TRACK         0x476689U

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

/** @brief Resolved condition, local phase and data quality for the weather illustration. */
typedef struct
{
    weather_sky_family_t family;
    weather_sky_phase_t phase;
    weather_sky_motif_t motif;
    weather_sky_quality_t quality;
} weather_sky_selection_t;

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
