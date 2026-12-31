/** @file App Manager display geometry compatibility declarations for application host tests. */
#ifndef APP_MANAGER_DISPLAY_GEOMETRY_H
#define APP_MANAGER_DISPLAY_GEOMETRY_H

#include <stddef.h>
#include <stdint.h>

/** @brief Minimum content distance from each edge of the lit display area. */
typedef struct app_manager_display_safe_inset
{
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} app_manager_display_safe_inset_t;

/** @brief Host fixtures model an unrounded display with zero inset. */
static inline void app_manager_display_get_safe_inset(app_manager_display_safe_inset_t *inset)
{
    if (inset == NULL)
    {
        return;
    }
    inset->left = 0;
    inset->top = 0;
    inset->right = 0;
    inset->bottom = 0;
}

#endif /* APP_MANAGER_DISPLAY_GEOMETRY_H */
