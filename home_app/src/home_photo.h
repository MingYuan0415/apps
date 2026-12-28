#ifndef __HOME_PHOTO_H__
#define __HOME_PHOTO_H__

#include "lvgl.h"
#include "photo_service.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief A wallpaper or its preview. Each mounted view owns its displayed pixels. */
typedef struct home_photo
{
    lv_obj_t *container;       /**< Container for landscape strips or a decoded photo. */
    bool preview;              /**< Select the smaller carousel artwork. */
    lv_obj_t *shade;           /**< Contrast behind the readouts on custom images. */
    photo_job_t *current;      /**< Completed photo retained through page transitions. */
    photo_job_t *load;         /**< Replacement being read while the current image stays visible. */
    lv_image_dsc_t descriptor; /**< LVGL view of the selected photo. */
    uint32_t generation;       /**< Last attempted SD mount. */
    uint32_t revision;         /**< Last attempted content version. */
    unsigned attempts;         /**< Remaining reads for this mount and content version. */
} home_photo_t;

/**
 * @brief Bind the retained photo before the first frame of a transition.
 * @param photo Zeroed mount state with an optional retained current photo.
 * @param parent Home root or preview card.
 * @param preview True for a style carousel card.
 */
void home_photo_create(home_photo_t *photo, lv_obj_t *parent, bool preview);

/**
 * @brief Load a saved wallpaper and follow card changes from a foreground timer.
 * @param photo Mounted background.
 * @param name Saved filename, constant until the next selection.
 * @return True while the foreground should poll for a result.
 */
bool home_photo_refresh(home_photo_t *photo, const char *name);

/**
 * @brief Adopt a successful exact-size load or restore the built-in artwork.
 * @param photo Mounted background.
 * @param job Completed job whose ownership transfers, or NULL for the default.
 */
void home_photo_select(home_photo_t *photo, photo_job_t *job);

/**
 * @brief Keep the displayed image available to the next Home mount.
 * @param photo Current view.
 * @param cache Session-owned reference, updated only when the image changes.
 */
void home_photo_cache(const home_photo_t *photo, photo_job_t **cache);

/**
 * @brief Cancel background reads, retaining displayed pixels through transitions.
 * @param photo Mounted background.
 */
void home_photo_pause(home_photo_t *photo);

/**
 * @brief Release the mounted view after parent deletion. The page keeps current.
 * @param photo Mount state.
 */
void home_photo_unmount(home_photo_t *photo);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_PHOTO_H__ */
