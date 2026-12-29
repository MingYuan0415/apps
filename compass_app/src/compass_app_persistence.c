#include "compass_app_persistence.h"

#include "nv_storage.h"
#include "nvs.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COMPASS_CALIBRATION_KEY     "compass_cal"
#define COMPASS_CALIBRATION_VERSION 1U

typedef struct compass_calibration_blob
{
    uint32_t version;
    compass_profile_t profile;
} compass_calibration_blob_t;

esp_err_t compass_app_persistence_load(compass_profile_t *profile)
{
    if (profile == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    memset(profile, 0, sizeof(*profile));
    compass_calibration_blob_t blob;
    size_t size = sizeof(blob);
    const esp_err_t result = nv_storage_get_blob(COMPASS_CALIBRATION_KEY, &blob,
        &size);

    if (result == ESP_ERR_NVS_NOT_FOUND || result == ESP_ERR_NVS_INVALID_LENGTH)
    {
        return ESP_OK;
    }
    if (result != ESP_OK)
    {
        return result;
    }
    if (size == sizeof(blob) && blob.version == COMPASS_CALIBRATION_VERSION &&
            compass_profile_valid(&blob.profile))
    {
        *profile = blob.profile;
    }
    return ESP_OK;
}

esp_err_t compass_app_persistence_save(const compass_profile_t *profile)
{
    if (!compass_profile_valid(profile))
    {
        return ESP_ERR_INVALID_ARG;
    }
    const compass_calibration_blob_t blob =
    {
        .version = COMPASS_CALIBRATION_VERSION,
        .profile = *profile,
    };

    return nv_storage_set_blob(COMPASS_CALIBRATION_KEY, &blob, sizeof(blob));
}

esp_err_t compass_app_persistence_reset(void)
{
    const esp_err_t result = nv_storage_erase_key(COMPASS_CALIBRATION_KEY);

    return result == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : result;
}
