#ifndef __HOME_SCHOOL_H__
#define __HOME_SCHOOL_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOME_FISH_COUNT    4
#define HOME_FOOD_COUNT    12
#define HOME_SWIM_MS       66U
#define HOME_FISH_WIDTH    22
#define HOME_FISH_HEIGHT   18
#define HOME_BUBBLE_FRAMES 10

/** @brief One fish in the tank's logical pixel grid. */
typedef struct home_fish
{
    float x, y;           /**< Center of the sprite. */
    float goal_x, goal_y; /**< Next idle swimming destination. */
    bool left;            /**< Direction of the mouth. */
    uint8_t rest;         /**< Idle pause in frames. */
    uint8_t bubble;       /**< Post-meal retreat in frames. */
    int16_t bubble_x, bubble_y; /**< Point where this fish caught a pellet. */
} home_fish_t;

/** @brief One sinking pellet. */
typedef struct home_pellet
{
    int16_t x, y; /**< Position in logical pixels. */
    uint8_t age;  /**< Age in frames, zero for a free slot. */
} home_pellet_t;

/** @brief Bounded simulation state for one Home face. */
typedef struct home_school
{
    home_fish_t fish[HOME_FISH_COUNT];      /**< Fish in sprite-sheet order. */
    home_pellet_t food[HOME_FOOD_COUNT];    /**< Up to four simultaneous feeds. */
    int width, height;                      /**< Tank dimensions in logical pixels. */
    uint32_t frame;                         /**< Tail and bubble phase. */
    uint32_t seed;                          /**< Local swimming sequence. */
    unsigned next;                          /**< First slot of the next feed. */
} home_school_t;

/**
 * @brief Place the fish in the open water below the clock.
 * @param school Simulation to initialize.
 * @param width Tank width in logical pixels.
 * @param height Tank height in logical pixels.
 */
void home_school_init(home_school_t *school, int width, int height);

/**
 * @brief Scatter three pellets near a tap, reusing the oldest group if full.
 * @param school Active simulation.
 * @param x Horizontal tap position in logical pixels.
 * @param y Vertical tap position in logical pixels.
 */
void home_school_feed(home_school_t *school, int x, int y);

/**
 * @brief Advance the fish and food by one animation frame.
 * @param school Active simulation.
 */
void home_school_step(home_school_t *school);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_SCHOOL_H__ */
