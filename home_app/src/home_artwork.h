#ifndef __HOME_ARTWORK_H__
#define __HOME_ARTWORK_H__

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Shared with the resource manifest. One logical pixel occupies four panel
 * pixels along each axis, or two pixels on the smaller carousel card. */
#define HOME_CARD_TOP     74
#define HOME_CARD_FOOTER  144
#define HOME_PIXEL        4
#define HOME_CARD_PIXEL   2
#define HOME_TAIL_WIDTH   5

/**
 * @brief Place the native strips of one background in a centered group.
 * @param parent Full face or preview card that clips the group.
 * @param id Base semantic ID of the first strip.
 * @param size Optional native size of the assembled canvas, in pixels.
 * @return Passive group of strips, or NULL for unavailable artwork.
 */
lv_obj_t *home_artwork_create(lv_obj_t *parent, uint32_t id, lv_point_t *size);

#ifdef __cplusplus
}
#endif

#endif /* __HOME_ARTWORK_H__ */
