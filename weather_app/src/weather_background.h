#ifndef __WEATHER_BACKGROUND_H__
#define __WEATHER_BACKGROUND_H__

#include "weather_theme.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A small portrait texture covers the panel without distorting the sun. */
#define WEATHER_SKY_WIDTH  112
#define WEATHER_SKY_HEIGHT 144
#define WEATHER_SKY_PIXELS (WEATHER_SKY_WIDTH * WEATHER_SKY_HEIGHT)

/**
 * @brief Paint a weather scene into the page's RGB565 cache.
 * @param selection is a resolved condition, phase and freshness.
 * @param overview leaves the upper right bright beside the main temperature.
 * @param pixels is a 4-byte aligned allocation of weather_background_buffer_size() bytes,
 *               or WEATHER_SKY_PIXELS colors for the compact texture.
 * @param width is the destination width in pixels.
 * @param height is the destination height in pixels.
 * @param swapped requests byte-swapped RGB565 for the expanded panel.
 *
 * The compact texture uses native byte order. Other unsupported sizes are ignored.
 */
void weather_background_paint(const weather_sky_selection_t *selection,
                              bool overview, uint16_t *pixels,
                              int width, int height, bool swapped);

/**
 * @brief Size the panel image, RGB888 source and two aligned filter rows.
 * @param width is the panel width in pixels.
 * @param height is the panel height in pixels.
 * @return Total bytes in one allocation, or zero to use the compact texture.
 */
size_t weather_background_buffer_size(int width, int height);

/**
 * @brief Expand 0x00RRGGBB sky pixels in place into packed RGB565.
 * @param pixels starts a 4-byte aligned allocation of weather_background_buffer_size()
 *               bytes holding WEATHER_SKY_PIXELS 0x00RRGGBB pixels.
 * @param width is the destination width in pixels.
 * @param height is the destination height in pixels.
 * @param swapped requests byte-swapped RGB565 for the display.
 */
void weather_background_expand(uint32_t *pixels, int width, int height, bool swapped);

#ifdef __cplusplus
}
#endif

#endif /* __WEATHER_BACKGROUND_H__ */
