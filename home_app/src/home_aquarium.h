#ifndef __HOME_AQUARIUM_H__
#define __HOME_AQUARIUM_H__

#include "home_school.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief One animated fish, with the built-in artwork for both directions. */
typedef struct home_sprite
{
    lv_obj_t *object;                 /**< Invalidation and drawing bounds. */
    const lv_image_dsc_t *body[2];    /**< Right-facing and left-facing bodies. */
    const lv_image_dsc_t *tail[2];    /**< Matching independently moving tails. */
    bool left;                        /**< Facing direction. */
    int flick;                        /**< Vertical tail offset in panel pixels. */
} home_sprite_t;

/** @brief One mounted fish tank or static style preview. */
typedef struct home_aquarium
{
    home_school_t school;                    /**< Simulation in logical cells. */
    home_sprite_t sprites[HOME_FISH_COUNT];   /**< One draw object per fish. */
    lv_obj_t *backdrop;                     /**< Native background group. */
    lv_obj_t *clock;                         /**< Pixel clock above the fish. */
    lv_obj_t *food;                          /**< Foreground pellets and bubbles. */
    uint32_t strip_count;                    /**< Background children before the overlays. */
    int unit;                                /**< Native pixels per logical cell. */
    char time[6];                            /**< HH:MM or --:--. */
    bool day;                                /**< Daytime palette. */
} home_aquarium_t;

/**
 * @brief Create a passive full-area pixel tank.
 * @param tank Zero-initialized mount state.
 * @param parent Full face or style thumbnail.
 * @param preview True for the static style thumbnail.
 * @return True if the native artwork is available.
 */
bool home_aquarium_create(home_aquarium_t *tank, lv_obj_t *parent, bool preview);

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

#ifdef __cplusplus
}
#endif

#endif /* __HOME_AQUARIUM_H__ */
