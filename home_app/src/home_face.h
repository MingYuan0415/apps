#ifndef __HOME_FACE_H__
#define __HOME_FACE_H__

#include "app_ui.h"
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct home_face
{
    app_ui_page_t page;
    lv_obj_t *date;
    lv_obj_t *battery;
    lv_obj_t *charge;
    lv_obj_t *time;
    lv_obj_t *day_marker;
    int day_minute;
    lv_obj_t *quality;
    lv_obj_t *weather;
    lv_obj_t *city;
    lv_obj_t *condition;
    lv_obj_t *temperature;
    lv_obj_t *image;
    lv_obj_t *forecast;
    lv_obj_t *stamp;
    lv_obj_t *alert;
    lv_obj_t *alert_title;
} home_face_t;

/** @brief Build the watch face and only the compiled product's context entries. */
void home_face_create(home_face_t *face, bool weather);

/**
 * @brief Position the day marker under the clock.
 * @param face Mounted watch face.
 * @param minute Local minute since midnight, or -1 if the time is unavailable.
 */
void home_face_set_day_minute(home_face_t *face, int minute);

/** @brief Refresh weather from a short-lived snapshot and return its next display boundary. */
time_t home_weather_refresh(home_face_t *face, time_t now);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_FACE_H__ */
