#ifndef __HOME_STYLES_PAGE_H__
#define __HOME_STYLES_PAGE_H__

#include "app_manager.h"
#include "home_app_persistence.h"
#include "photo_service.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HOME_STYLES_PAGE_ID "styles"

/** @brief Committed Home preferences and pixels, owned by the pinned root Page. */
typedef struct home_style_session
{
    home_style_prefs_t prefs; /**< Last successful read or write. */
    photo_job_t *wallpaper;   /**< Shared only with a preview of this selection. */
    bool loaded;              /**< False after a storage read error. */
} home_style_session_t;

/**
 * @brief Get the Home session on the UI worker, retrying an unsuccessful read.
 * @return Root-owned session valid until the Home root stops.
 */
home_style_session_t *home_style_session_get(void);

/** @brief Reserve style edits for the picker or an incoming wallpaper commit. */
bool home_style_try_edit(void);

/** @brief Release a successful home_style_try_edit() reservation. */
void home_style_end_edit(void);

/** @brief Home face carousel and its SD wallpaper picker. */
extern const app_manager_page_definition_t home_styles_page_definition;

#ifdef __cplusplus
}
#endif

#endif /* __HOME_STYLES_PAGE_H__ */
