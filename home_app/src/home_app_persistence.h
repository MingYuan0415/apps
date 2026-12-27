#ifndef __HOME_APP_PERSISTENCE_H__
#define __HOME_APP_PERSISTENCE_H__

#include "home_shortcuts.h"

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Stable values stored by the Home style picker. */
typedef enum home_style
{
    HOME_STYLE_TODAY = 0,
    HOME_STYLE_AQUARIUM,
    HOME_STYLE_PHOTO,
    HOME_STYLE_COUNT
} home_style_t;

#define HOME_WALLPAPER_BYTES 256U

/** @brief Switching faces preserves the last wallpaper selection. */
typedef struct home_style_prefs
{
    home_style_t style;  /**< Active face, initially HOME_STYLE_AQUARIUM. */
    char wallpaper[HOME_WALLPAPER_BYTES]; /**< DCIM filename, empty for the built-in landscape. */
} home_style_prefs_t;

/**
 * @brief Load the Home style preference.
 * @param prefs receives safe defaults when the key is absent or invalid.
 * @return ESP_OK, or an NVS read error.
 */
esp_err_t home_style_load(home_style_prefs_t *prefs);

/**
 * @brief Persist the Home style preference.
 * @param prefs is the complete preference to store.
 * @return ESP_OK on success; ESP_ERR_INVALID_ARG for an invalid value;
 *         otherwise an NVS write error.
 */
esp_err_t home_style_save(const home_style_prefs_t *prefs);

/**
 * @brief Load the Home shortcut selection.
 * @param prefs receives defaults when the key is absent or corrupt.
 * @return ESP_OK, or an NVS read error.
 */
esp_err_t home_app_persistence_load(home_shortcut_prefs_t *prefs);

/**
 * @brief Persist the Home shortcut selection.
 * @param prefs is the complete selection snapshot.
 * @return ESP_OK, or an NVS write error.
 */
esp_err_t home_app_persistence_save(const home_shortcut_prefs_t *prefs);

/**
 * @brief Erase the Home shortcuts and style during factory reset.
 * @return ESP_OK when absent or erased, otherwise an NVS error.
 */
esp_err_t home_app_persistence_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_APP_PERSISTENCE_H__ */
