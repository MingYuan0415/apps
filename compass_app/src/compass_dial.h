#ifndef __COMPASS_DIAL_H__
#define __COMPASS_DIAL_H__

#include "lvgl.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief The mounted compass view. No worker retains these widgets. */
typedef struct compass_dial
{
    lv_obj_t *root;
    lv_obj_t *action;
    lv_obj_t *action_label;
    lv_obj_t *ticks;
    lv_obj_t *rose;
    lv_obj_t *marks[8];
    lv_obj_t *angle;
    lv_obj_t *direction;
    lv_obj_t *prompt;
    lv_obj_t *headline;
    lv_obj_t *detail;
    lv_obj_t *primary;
    lv_obj_t *primary_label;
    lv_obj_t *progress;
    lv_obj_t *footer;
    unsigned degrees;
    unsigned field;
    int progress_degrees;
    bool live;
    bool single;
} compass_dial_t;

/**
 * @brief Build the 480-pixel dial and its calibration controls.
 * @param dial Empty view owned by the page.
 * @param screen Page screen.
 * @param action Click callback for the one visible action.
 * @param user_data Page state passed to the click callback.
 */
void compass_dial_create(compass_dial_t *dial, lv_obj_t *screen,
                         lv_event_cb_t action, void *user_data);

/**
 * @brief Rotate the card under the fixed top index.
 * @param dial Mounted view.
 * @param degrees Clockwise heading in whole degrees.
 * @param field Rounded magnetic field strength in microtesla.
 * @param single Whether only one sensor contributes.
 */
void compass_dial_bearing(compass_dial_t *dial, unsigned degrees, unsigned field, bool single);

/**
 * @brief Replace all directional information with a prompt.
 * @param dial Mounted view.
 * @param headline Main state caption.
 * @param detail Instruction below the caption.
 * @param primary Center button caption or NULL.
 * @param action Header button caption or NULL.
 * @param progress_degrees Collection arc from 0 through 360 degrees, or -1 outside a sweep.
 */
void compass_dial_prompt(compass_dial_t *dial, const char *headline, const char *detail,
                         const char *primary, const char *action, int progress_degrees);

#ifdef __cplusplus
}
#endif

#endif /* __COMPASS_DIAL_H__ */
