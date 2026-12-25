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

/**
 * @brief Check that the panel fits the in-place filter and its two scanlines.
 * @param width is the panel width in pixels.
 * @param height is the panel height in pixels.
 * @return True if the compact sky can expand to this panel.
 */
bool weather_background_can_expand(int width, int height);

/**
 * @brief Expand a painted sky in place, keeping the compact texture on fallback.
 * @param pixels holds the compact sky at the start of a panel-sized buffer.
 * @param width is the destination width in pixels.
 * @param height is the destination height in pixels.
 * @param swapped requests byte-swapped RGB565 for the display.
 */
void weather_background_expand(uint16_t *pixels, int width, int height, bool swapped);

#ifdef __cplusplus
}
#endif

#endif /* __WEATHER_BACKGROUND_H__ */
