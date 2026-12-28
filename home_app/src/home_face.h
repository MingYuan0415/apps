#ifndef __HOME_FACE_H__
#define __HOME_FACE_H__

#include "app_ui.h"
#include "home_app_persistence.h"
#include "home_aquarium.h"
#include "home_photo.h"
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Day/night artwork and second ring shared by Today and its preview. */
typedef struct home_dial
{
    lv_obj_t *horizon;
    lv_obj_t *ring;
    lv_obj_t *ticks;
    uint32_t scene_id;
    bool preview; /**< Use the carousel export of each horizon. */
    lv_color_t accent;
} home_dial_t;

/** @brief Widgets owned by one mounted Home screen. */
typedef struct home_face
{
    lv_obj_t *root;
    home_aquarium_t tank; /**< Pixel fish scene, when mounted. */
    home_photo_t photo;   /**< Photo background, when mounted. */
    lv_obj_t *readouts;   /**< Photo clock, date, power and page dots. */
    uint32_t hidden_at;   /**< Start of the temporary full-photo view. */
    home_dial_t dial;
    lv_obj_t *date;
    lv_obj_t *battery;
    lv_obj_t *charge;
    lv_obj_t *time;
    lv_obj_t *seconds;
    int32_t ring_angle; /**< Second-ring end angle in degrees; -1 before sync, 0 once a minute drain starts. */
    lv_obj_t *quality;
    lv_obj_t *weather;
    lv_obj_t *city;
    lv_obj_t *condition;
    lv_obj_t *temperature;
    lv_obj_t *image;
    lv_obj_t *weather_arrow;
    lv_obj_t *forecast;
    lv_obj_t *stamp;
    lv_obj_t *alert;
    lv_obj_t *alert_title;
} home_face_t;

/**
 * @brief Build the watch face with the compiled product's entry points.
 * @param face Receives the mounted widgets.
 * @param screen Current page screen.
 * @param style Selected face.
 */
void home_face_create(home_face_t *face, lv_obj_t *screen, home_style_t style);

/**
 * @brief Match the horizon, track and ticks to local time.
 * @param dial Mounted Today artwork.
 * @param hour Local hour, or -1 when unavailable.
 * @return True if the day/night palette changed.
 */
bool home_dial_set_hour(home_dial_t *dial, int hour);

/**
 * @brief Match the dial and readouts to the local hour.
 * @param face Mounted watch face.
 * @param hour Local clock hour, or -1 when unavailable.
 */
void home_face_set_hour(home_face_t *face, int hour);

/**
 * @brief Add the two-page Home indicator over the full-screen page root.
 * @param root Full-screen page root.
 * @param active_index Zero for the face, one for the favorites panel.
 * @param parent_pad_bottom Bottom padding of `root` to compensate so the dots
 * anchor to the screen edge rather than the padded content box.
 */
void home_page_indicator_create(lv_obj_t *root, uint8_t active_index,
                                int32_t parent_pad_bottom);

/**
 * @brief Refresh the conditions and warnings from a short-lived snapshot.
 * @param face Mounted watch face.
 * @param now Local clock as Unix time, or -1 if unavailable.
 * @return Next display boundary, or zero if none is scheduled.
 */
time_t home_weather_refresh(home_face_t *face, time_t now);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_FACE_H__ */
