#ifndef __HOME_AQUARIUM_H__
#define __HOME_AQUARIUM_H__

#include "home_school.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief One mounted fish tank or static style preview. */
typedef struct home_aquarium
{
    home_school_t school;        /**< Local simulation with no timer ownership. */
    lv_obj_t *image;             /**< Scaled nearest-neighbor image. */
    lv_image_dsc_t frame;        /**< RGB565 frame borrowed by the image. */
    const lv_image_dsc_t *fish;  /**< Packed fish atlas in the resource partition. */
    uint16_t *water;             /**< Backdrop immediately following the frame. */
    char time[6];                /**< Baked clock digits. */
    bool day;                    /**< Daytime palette. */
} home_aquarium_t;

/**
 * @brief Create a passive full-area pixel tank.
 * @param tank Zero-initialized mount state.
 * @param parent Full face or style thumbnail.
 * @return True if the tank has a drawable frame.
 */
bool home_aquarium_create(home_aquarium_t *tank, lv_obj_t *parent);

/**
 * @brief Refresh the clock and local day/night colors on change.
 * @param tank Mounted tank.
 * @param time Five ASCII characters in HH:MM format, or "--:--".
 * @param hour Local hour, negative if unknown.
 */
void home_aquarium_clock(home_aquarium_t *tank, const char *time, int hour);

/**
 * @brief Draw the next frame, invalidating the moving regions.
 * @param timer Foreground animation timer with tank as user data.
 */
void home_aquarium_tick(lv_timer_t *timer);

/**
 * @brief Drop food in the full-screen tank.
 * @param tank Mounted tank.
 * @param point Screen coordinates.
 */
void home_aquarium_feed(home_aquarium_t *tank, lv_point_t point);

/**
 * @brief Release pixels after the parent and image have been deleted.
 * @param tank Mount state.
 */
void home_aquarium_release(home_aquarium_t *tank);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_AQUARIUM_H__ */
