#include "home_artwork.h"

#include "app_manager.h"
#include "app_ui.h"

lv_obj_t *home_artwork_create(lv_obj_t *parent, uint32_t id, lv_point_t *size)
{
    const lv_image_dsc_t *strip = NULL;
    if (app_manager_get_image(id, &strip) != ESP_OK || strip == NULL)
    {
        return NULL;
    }
    lv_obj_t *group = lv_obj_create(parent);
    if (group == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(group);
    app_ui_make_passive(group, false);

    /* All strips point into mmap. The group keeps the artwork centered while
     * the carousel crops the edges of the two neighboring cards. */
    const int32_t width = strip->header.w;
    int32_t top = 0;
    uint32_t part = 0;
    do
    {
        lv_obj_t *image = lv_image_create(group);
        if (image == NULL)
        {
            lv_obj_delete(group);
            return NULL;
        }
        app_ui_make_passive(image, false);
        lv_image_set_src(image, strip);
        lv_obj_set_pos(image, 0, top);
        top += strip->header.h;
        ++part;
    }
    while (app_manager_get_image(APP_MANAGER_IMAGE_VARIANT(id, part), &strip) == ESP_OK);
    lv_obj_set_size(group, width, top);
    lv_obj_center(group);
    if (size != NULL)
    {
        size->x = width;
        size->y = top;
    }
    return group;
}
