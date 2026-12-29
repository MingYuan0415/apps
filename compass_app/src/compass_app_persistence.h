#ifndef __COMPASS_APP_PERSISTENCE_H__
#define __COMPASS_APP_PERSISTENCE_H__

#include "compass_math.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load a validated compass profile on a storage worker.
 * @param profile Receives the calibration, or zeroes when not calibrated.
 * @return ESP_OK for a valid or missing profile, otherwise a storage error.
 */
esp_err_t compass_app_persistence_load(compass_profile_t *profile);

/**
 * @brief Commit both sensors in a single versioned record.
 * @param profile Validated profile to store.
 * @return ESP_OK or a validation or storage error.
 */
esp_err_t compass_app_persistence_save(const compass_profile_t *profile);

/**
 * @brief Clear compass calibration during a factory reset.
 * @return ESP_OK if the key is absent or erased, otherwise a storage error.
 */
esp_err_t compass_app_persistence_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* __COMPASS_APP_PERSISTENCE_H__ */
