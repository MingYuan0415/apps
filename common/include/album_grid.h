#ifndef __ALBUM_GRID_H__
#define __ALBUM_GRID_H__

#include "lvgl.h"
#include "photo_service.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct album_grid album_grid_t;
typedef void (*album_open_cb_t)(void *context, uint32_t index);

/** @brief Mount a borrowed photo index for an album or picker in a page-owned viewport. */
album_grid_t *album_grid_create(lv_obj_t *viewport, int32_t top, const photo_result_t *index,
                                int32_t scroll_y, album_open_cb_t open, void *context);
/** @brief Poll thumbnails and fill the visible rows from the foreground UI timer. */
void album_grid_tick(album_grid_t *grid);
/** @brief Current vertical scroll offset, for later restoration. */
int32_t album_grid_scroll_y(const album_grid_t *grid);
/** @brief Drop all jobs, widgets and image references. */
void album_grid_destroy(album_grid_t *grid);

#ifdef __cplusplus
}
#endif
#endif /* __ALBUM_GRID_H__ */
