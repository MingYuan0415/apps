#ifndef __HOME_WALLPAPER_H__
#define __HOME_WALLPAPER_H__

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HOME_WALLPAPER_BYTES 256U

/**
 * @brief Read the committed photo clock selection from a background task.
 * @param active Receives whether Home uses the photo clock.
 * @param filename Receives the bare DCIM name, empty for the built-in image.
 * @return ESP_OK or the preference read error.
 */
esp_err_t home_wallpaper_get(bool *active, char filename[HOME_WALLPAPER_BYTES]);

/**
 * @brief Verify and select the photo clock from a background task.
 * @param filename Bare DCIM name, or an empty string for the built-in image.
 * @param generation SD mount generation verified by the caller.
 * @param revision SD content revision verified by the caller.
 * @param width Native display width in pixels.
 * @param height Native display height in pixels.
 * @return ESP_OK once saved, ESP_ERR_INVALID_STATE during local editing, or a
 *         photo service or preference write error.
 */
esp_err_t home_wallpaper_set(const char *filename, uint32_t generation, uint32_t revision,
                             uint16_t width, uint16_t height);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_WALLPAPER_H__ */
