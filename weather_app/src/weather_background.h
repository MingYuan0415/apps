#ifndef __WEATHER_BACKGROUND_H__
#define __WEATHER_BACKGROUND_H__

#include "weather_theme.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A small portrait texture covers either panel without distorting the sun. */
#define WEATHER_SKY_WIDTH  112
#define WEATHER_SKY_HEIGHT 144
#define WEATHER_SKY_PIXELS (WEATHER_SKY_WIDTH * WEATHER_SKY_HEIGHT)

/**
 * @brief Paint a stable weather scene in native RGB565 for the mounted page.
 * @param selection is a resolved condition, phase and freshness.
 * @param overview leaves the upper right bright beside the main temperature.
 * @param pixels receives WEATHER_SKY_PIXELS colors in row-major order.
 */
void weather_background_paint(const weather_sky_selection_t *selection,
                              bool overview, uint16_t *pixels);

#ifdef __cplusplus
}
#endif

#endif /* __WEATHER_BACKGROUND_H__ */
