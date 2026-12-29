/** @file App Manager compatibility declarations for application host tests. */
#ifndef __APPS_HOST_APP_MANAGER_H__
#define __APPS_HOST_APP_MANAGER_H__

#include "app_manager_types.h"
#include "app_manager_image.h"

/** @brief Standalone App tests run without a motor backend. */
static inline void app_manager_haptics_play(app_manager_haptic_t effect)
{
    (void)effect;
}

/** @brief Standalone App tests run without a product profile. */
static inline const app_manager_device_info_t *app_manager_get_device_info(void)
{
    return NULL;
}

/* Host-only descriptor export: supplies the subset of fields host fixtures
 * read, links one definition per application TU, and never uses the linker
 * section. */
#define APP_MANAGER_APP_EXPORT_META(n, icon_value, nm, aid, root_id, app_flags, \
                                    routes, order, subtitle) \
    __attribute__((used)) static const app_manager_app_desc_t \
    _app_manager_app_unused_##n = \
    { \
        .id = (aid), \
        .root_page_id = (root_id), \
        .page_routes = (routes), \
        .page_route_count = sizeof(routes) / sizeof((routes)[0]), \
        .display_name = (nm), \
        .launcher_order = (uint16_t)(order), \
        .launcher_subtitle = (subtitle), \
    }

#define APP_MANAGER_APP_EXPORT_META_CARD(n, icon_value, nm, aid, root_id, \
                                         app_flags, routes, order, subtitle, \
                                         control_card) \
    __attribute__((used)) static const app_manager_app_desc_t \
    _app_manager_app_unused_##n = \
    { \
        .id = (aid), \
        .root_page_id = (root_id), \
        .page_routes = (routes), \
        .page_route_count = sizeof(routes) / sizeof((routes)[0]), \
        .display_name = (nm), \
        .launcher_order = (uint16_t)(order), \
        .launcher_subtitle = (subtitle), \
        .control_center_card = NULL, \
    }

/** @brief Font roles exposed to application fixtures. */
typedef enum
{
    APP_THEME_FONT_BODY = 0,
    APP_THEME_FONT_SMALL,
    APP_THEME_FONT_HEAD,
    APP_THEME_FONT_BIGL,
    APP_THEME_FONT_HUGE,
    APP_THEME_FONT_TITLE,
    APP_THEME_FONT_MAX,
} app_theme_font_id_t;

/** @brief Admit and copy one fake asynchronous navigation request. */
esp_err_t app_manager_navigate_async(const app_manager_nav_request_t *request,
                                     app_manager_nav_completion_cb_t completion,
                                     void *context);
/** @brief Return the fake screen owned by the current page callback. */
lv_obj_t *app_manager_this_page_screen(void);
/** @brief Bind a fallback navigation button to the fake page. */
void app_manager_this_page_bind_back(lv_obj_t *button);
/** @brief Queue immediate screen-off in device page fixtures. */
esp_err_t app_manager_pm_request_screen_off(void);
/** @brief Return the fake copied navigation arguments for the current page. */
const app_manager_typed_blob_t *app_manager_this_page_arguments(void);
/** @brief Queue a fake request with stable copied identifiers. */
void app_ui_request_open_page(const char *app_id, const char *page_id);
/** @brief Queue a fake run request with a stable copied identifier. */
void app_ui_request_run(const char *app_id);
/** @brief Return one fake theme font. */
const lv_font_t *app_manager_get_font(app_theme_font_id_t id);
/** @brief Report whether a fixture App is registered. */
bool app_manager_builtin_has_app(const char *app_id);
/** @brief Open the fake builtin descriptor list. */
const app_manager_app_desc_t *app_manager_builtin_list_open(void);
/** @brief Return the descriptor after prev in the fake list. */
const app_manager_app_desc_t *app_manager_builtin_list_get_next(
    const app_manager_app_desc_t *prev);

#endif /* __APPS_HOST_APP_MANAGER_H__ */
