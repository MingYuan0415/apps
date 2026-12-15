#ifndef __WEATHER_BACKGROUND_H__
#define __WEATHER_BACKGROUND_H__

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "weather_theme.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WEATHER_BACKGROUND_STAR_COUNT     16U
#define WEATHER_BACKGROUND_SPARKLE_COUNT   2U
#define WEATHER_BACKGROUND_CLOUD_PARTS     4U
#define WEATHER_BACKGROUND_FOG_COUNT       3U
#define WEATHER_BACKGROUND_PARTICLE_COUNT  8U

/** @brief Page-owned sky image, composition buffer and fallback strip. */
typedef struct weather_background
{
    lv_obj_t *root;
    lv_obj_t *sky_image;
    lv_obj_t *motif_layer;
    lv_obj_t *bolt;
    lv_image_dsc_t sky_dsc;
    uint8_t *sky_pixels;
    lv_draw_buf_t cache;
    int32_t width;
    int32_t height;
    weather_sky_selection_t selection;
    bool valid;
} weather_background_t;

/**
 * @brief Create the background object tree under a page root.
 *
 * All created objects are passive and use flat colors without gradients,
 * shadows, blur, or image-file resources. The sky uses a small runtime-tiled
 * dithered RGB565 strip to avoid visible RGB565 banding.
 *
 * @param background receives the created object handles and is zeroed first.
 * @param page_root owns the background objects.
 */
void weather_background_create(weather_background_t *background,
                               lv_obj_t *page_root);

/**
 * @brief Apply a resolved weather selection to the background objects.
 *
 * Capture the resolved sky and decorations together, falling back to a
 * tiled sky or a solid color when memory is constrained.
 *
 * @param background is the object tree created by weather_background_create.
 * @param selection is the resolved weather appearance state.
 */
void weather_background_apply(weather_background_t *background,
                              const weather_sky_selection_t *selection);

/**
 * @brief Release the runtime sky buffer before the owning page is destroyed.
 *
 * The LVGL objects themselves are page-owned and are released by the page
 * destroy path; this only frees the background's heap buffer.
 *
 * @param background is the object tree created by weather_background_create.
 */
void weather_background_destroy(weather_background_t *background);
#ifdef __cplusplus
}
#endif

#endif /* __WEATHER_BACKGROUND_H__ */
