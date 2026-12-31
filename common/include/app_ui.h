#ifndef __APP_UI_H__
#define __APP_UI_H__

#include <stdbool.h>
#include <stddef.h>

#include "app_manager.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Whether file operations target non-removable board storage. */
static inline bool app_ui_has_internal_storage(void)
{
    const app_manager_device_info_t *device = app_manager_get_device_info();
    return device != NULL && device->internal_storage;
}

/**
 * @brief Create an opaque full-screen root with caller-owned composition.
 * @param screen Mounted Page Screen.
 * @param background RGB canvas color.
 * @return Passive root with zero padding, or NULL on failure.
 */
lv_obj_t *app_ui_root_create(lv_obj_t *screen, uint32_t background);

/** @brief Screen edge used when querying the physical content inset. */
typedef enum app_ui_safe_edge
{
    APP_UI_SAFE_LEFT,
    APP_UI_SAFE_TOP,
    APP_UI_SAFE_RIGHT,
    APP_UI_SAFE_BOTTOM
} app_ui_safe_edge_t;

/**
 * @brief Return the content edge distance for one side of the display.
 *
 * @param edge selects the screen side.
 * @param preferred is the layout margin already used by the caller.
 * @return The larger of @p preferred and the display's physical inset.
 */
int32_t app_ui_safe_edge(app_ui_safe_edge_t edge, int32_t preferred);

/**
 * @brief Raise existing padding on an object to the display's physical inset.
 *
 * Reads the object's current padding on each selected side and raises only a
 * smaller value. Call it after applying page-specific padding so later local
 * overrides cannot move content into a rounded display corner.
 *
 * @param obj Container to adjust.
 * @param horizontal Apply the left and right insets.
 * @param top Apply the top inset.
 * @param bottom Apply the bottom inset.
 */
void app_ui_apply_safe_padding(lv_obj_t *obj, bool horizontal, bool top, bool bottom);

/** @brief Handles for the standard and headerless page layouts. */
typedef struct app_ui_page
{
    lv_obj_t *root;    /**< Full-screen root object. */
    lv_obj_t *header;  /**< Heading at the start of the scroll flow or workspace. */
    lv_obj_t *header_text; /**< Passive title/subtitle container. */
    lv_obj_t *back;    /**< Conditional back button or explicit cancel action. */
    lv_obj_t *content; /**< Scroll owner or fixed workspace body. */
    lv_obj_t *title;   /**< Header title label. */
    lv_obj_t *subtitle; /**< Optional header subtitle label. */
} app_ui_page_t;

/** @brief Immutable local colors for controls, messages and overlays. */
typedef struct app_ui_palette
{
    uint32_t background; /**< Canvas and text on the primary action. */
    uint32_t surface;    /**< Rows and secondary controls. */
    uint32_t sheet;      /**< Elevated surfaces. */
    uint32_t pressed;    /**< Touch highlight and separators. */
    uint32_t ink;        /**< Primary text. */
    uint32_t muted;      /**< Supporting text. */
    uint32_t accent;     /**< Interactive selection. */
} app_ui_palette_t;

/**
 * @brief Bind static colors to a custom page root before adding controls.
 * @param root Created by app_ui_root_create. The binding owns its user data.
 * @param palette Static colors that outlive the page.
 */
void app_ui_palette_bind(lv_obj_t *root, const app_ui_palette_t *palette);

/** @brief Bind local colors to a page and style its existing heading. */
void app_ui_page_set_palette(app_ui_page_t *page, const app_ui_palette_t *palette);

/** @brief Resolve local colors at a widget or use the system defaults. */
const app_ui_palette_t *app_ui_palette_for(lv_obj_t *object);

/** @brief Spacing and scroll presets for the standard header layout. */
typedef enum
{
    APP_UI_PAGE_OVERVIEW, /**< Live readouts and navigation entries. */
    APP_UI_PAGE_SELECTION, /**< A scrollable list of destinations or choices. */
    APP_UI_PAGE_FOCUS, /**< One fixed workspace that owns its own gestures. */
    APP_UI_PAGE_DIALOG, /**< One fixed workspace with explicit cancel. */
    APP_UI_PAGE_STATUS /**< A result, explanation and recovery action. */
} app_ui_page_kind_t;

/**
 * @brief Create a scrolling page or a single-screen workspace.
 * @param page receives the page objects.
 * @param title is the page heading, or NULL to omit it.
 * @param kind selects the content composition.
 */
void app_ui_page_create_task(app_ui_page_t *page, const char *title, app_ui_page_kind_t kind);

/**
 * @brief Style a full-width roller with three clearly separated choices.
 * @param roller is a mounted LVGL roller.
 */
void app_ui_roller_style(lv_obj_t *roller);

/** @brief Live summary with a single destination and no embedded actions. */
typedef struct app_ui_activity
{
    lv_obj_t *title;
    lv_obj_t *detail;
    lv_obj_t *value;
} app_ui_activity_t;

/**
 * @brief Create a navigable two-line status card.
 * @param parent hosts the whole card.
 * @param activity receives the labels refreshed by the service owner.
 * @param open handles a click anywhere in the row.
 * @return ESP_OK on success, or an allocation error.
 */
esp_err_t app_ui_activity_create(lv_obj_t *parent, app_ui_activity_t *activity,
                                 lv_event_cb_t open);

/** @brief Visual weight of a pill button. */
typedef enum
{
    APP_UI_BUTTON_SECONDARY = 0, /**< L2 surface fill; default. */
    APP_UI_BUTTON_PRIMARY,       /**< Accent fill; the one main action. */
    APP_UI_BUTTON_DANGER,        /**< Destructive tint with coral caption. */
} app_ui_button_kind_t;

/** @brief Semantic color applied to dynamic status text. */
typedef enum
{
    APP_UI_STATUS_NEUTRAL = 0, /**< Secondary informational text. */
    APP_UI_STATUS_ACCENT,      /**< Active or in-progress state. */
    APP_UI_STATUS_SUCCESS,     /**< Successful or available state. */
    APP_UI_STATUS_WARNING,     /**< Degraded state requiring attention. */
    APP_UI_STATUS_ERROR,       /**< Failed or unavailable state. */
} app_ui_status_t;

/**
 * @brief Create and style one full-screen application page.
 * @param page receives the created LVGL object handles.
 * @param title is the page header text.
 * @param show_back allows a fallback when edge navigation is disabled.
 */
void app_ui_page_create(app_ui_page_t *page, const char *title, bool show_back);

/**
 * @brief Create a headerless, padded column with the root as its content.
 * @param page receives the created root and content objects.
 */
void app_ui_page_create_home(app_ui_page_t *page);

/**
 * @brief Set the canvas behind the transparent header and content.
 * @param page Mounted page.
 * @param background RGB background of the page root.
 */
void app_ui_page_set_background(app_ui_page_t *page, uint32_t background);

/**
 * @brief Replace the primary text in a page header.
 * @param page owns the header.
 * @param title is copied by LVGL into the title label.
 */
void app_ui_page_set_title(app_ui_page_t *page, const char *title);

/**
 * @brief Add or replace the secondary text in a page header.
 * @param page owns the header.
 * @param subtitle is optional; NULL or an empty string clears the subtitle.
 */
void app_ui_page_set_subtitle(app_ui_page_t *page, const char *subtitle);
/**
 * @brief Delete a page root and clear all stored object pointers.
 * @param page owns the page objects to delete.
 */
void app_ui_page_destroy(app_ui_page_t *page);

/**
 * @brief Add a section label to a page container.
 * @param parent is the LVGL parent object.
 * @param text is the section label text.
 * @return Created label object.
 */
lv_obj_t *app_ui_add_section(lv_obj_t *parent, const char *text);

/**
 * @brief Create one shared UI glyph image, or a symbol fallback.
 *
 * Resolves @p image_id through app_manager_get_sized_image(). A missing
 * resource uses a centered LVGL-symbol label.
 *
 * @param parent is the LVGL parent object.
 * @param image_id is the semantic image ID, or zero to force the fallback.
 * @param fallback_symbol is the LVGL symbol used when the image is missing.
 * @param size selects the design slot and native export. Zero selects 28.
 * @return Created image or label object, or NULL on allocation failure.
 */
lv_obj_t *app_ui_image(lv_obj_t *parent, uint32_t image_id,
                       const char *fallback_symbol, int32_t size);

/**
 * @brief Create a foreground timer in the passive MOUNT state.
 *
 * The timer is created for page/state ownership but starts paused. A Page
 * RESUME callback activates it with lv_timer_resume(); PAUSE must pause or
 * delete it before the Page leaves the foreground.
 *
 * @param callback runs while the Page is resumed.
 * @param period_ms is the timer period.
 * @param user_data is forwarded to callback.
 * @return Created timer, already paused, or NULL on LVGL allocation failure.
 */
lv_timer_t *app_ui_timer_create_passive(void (*callback)(lv_timer_t *timer),
                                        uint32_t period_ms,
                                        void *user_data);

/**
 * @brief Apply one color to a glyph created by app_ui_image.
 *
 * Sets the text color for a symbol fallback and the image recolor for a real
 * image, so a single call tints either representation.
 *
 * @param icon is an app_ui_image result, or NULL.
 * @param color is the RGB color.
 */
void app_ui_icon_set_color(lv_obj_t *icon, uint32_t color);

/** @brief Create an unstyled touch target with click-only semantics. */
lv_obj_t *app_ui_button_target_create(lv_obj_t *parent, int32_t width, int32_t height,
                                      lv_event_cb_t callback, void *user_data);

/** @brief Create a transparent Back target with caller-selected ink. */
lv_obj_t *app_ui_back_create(lv_obj_t *parent, uint32_t color);

/** @brief Tint the current glyph or symbol fallback of a single-icon control. */
void app_ui_icon_button_set_color(lv_obj_t *button, uint32_t color);

/** @brief Receive a completed pull-to-refresh gesture. */
typedef void (*app_ui_pull_refresh_cb_t)(void *user_data);

/** @brief Caller-owned pull-to-refresh state for one page. */
typedef struct app_ui_pull_refresh
{
    lv_obj_t *root;                  /**< Page root owning the occluded hint. */
    lv_obj_t *hint;                  /**< Top hint container, revealed on pull. */
    lv_obj_t *hint_label;            /**< Hint text label. */
    lv_obj_t *header;                /**< Optional heading outside the scroll owner. */
    lv_obj_t *content;               /**< Page scroll owner receiving the drag. */
    app_ui_pull_refresh_cb_t on_refresh; /**< Invoked on release past threshold. */
    void *user_data;                 /**< Forwarded to on_refresh. */
    int32_t start_y;                 /**< Press y captured at gesture start. */
    int32_t offset;                  /**< Downward offset of the scroll content. */
    bool armed;                      /**< Pull passed the trigger threshold. */
    bool tracking;                   /**< The gesture may still become a pull. */
    bool refreshing;                 /**< A refresh is in progress. */
    bool attached;                   /**< Gesture handlers are enabled. */
    bool root_was_clickable;         /**< Root click state before handlers. */
    void *root_event;                /**< Root event descriptor, or NULL. */
    void *content_event;             /**< Content event descriptor, or NULL. */
    void *timeout;                   /**< Bounded refresh fallback timer, or NULL. */
} app_ui_pull_refresh_t;

/**
 * @brief Enable pull-to-refresh on a movable content layer.
 *
 * Adds a hint strip that stays hidden while the page is at rest and stores the
 * foreground gesture configuration. A later RESUME uses
 * app_ui_pull_refresh_resume() to install handlers. The content and its
 * inline heading move together to reveal the hint.
 * Release past the threshold (about 25 px of 56) fires on_refresh; the
 * page then stays open at the hint until
 * app_ui_pull_refresh_set_refreshing(refresh, false). Clickable rows can
 * participate by bubbling pointer events to the content.
 *
 * Pages created with app_ui_page_create_home() have no separate content layer
 * (root == content) and are ignored: @p refresh is left zeroed and detached.
 *
 * @param refresh is caller-owned state that must outlive the page content.
 * @param page supplies a root, optional header, and distinct content scroll owner.
 * @param on_refresh runs on the UI worker after the gesture commits.
 * @param user_data is forwarded to on_refresh.
 */
void app_ui_pull_refresh_attach(app_ui_pull_refresh_t *refresh,
                                app_ui_page_t *page,
                                app_ui_pull_refresh_cb_t on_refresh,
                                void *user_data);

/**
 * @brief Finish a refresh and animate the page back to rest.
 * @param refresh is the state passed to app_ui_pull_refresh_attach.
 * @param refreshing is false to close the pull; true is a no-op.
 */
void app_ui_pull_refresh_set_refreshing(app_ui_pull_refresh_t *refresh,
                                        bool refreshing);

/**
 * @brief Stop foreground pull-to-refresh activity without forgetting the Page.
 *
 * Cancels the fallback timer and any in-flight translation, removes the
 * foreground gesture handlers, and keeps the caller-owned Page/object pointers
 * so a later RESUME can call app_ui_pull_refresh_resume().
 *
 * @param refresh is the state passed to app_ui_pull_refresh_attach.
 */
void app_ui_pull_refresh_pause(app_ui_pull_refresh_t *refresh);

/**
 * @brief Reinstall gesture handlers after PAUSE.
 * @param refresh is the state previously passed to app_ui_pull_refresh_pause.
 */
void app_ui_pull_refresh_resume(app_ui_pull_refresh_t *refresh);

/**
 * @brief Forget a pull-to-refresh registration before the page is destroyed.
 * @param refresh is the state passed to app_ui_pull_refresh_attach.
 */
void app_ui_pull_refresh_detach(app_ui_pull_refresh_t *refresh);
/**
 * @brief Add a clickable application action row.
 * @param parent is the LVGL parent object.
 * @param symbol is the optional LVGL symbol text.
 * @param title is the primary row text.
 * @param subtitle is the optional secondary text.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created action object.
 */
lv_obj_t *app_ui_add_action(lv_obj_t *parent, const char *symbol,
                            const char *title, const char *subtitle,
                            lv_event_cb_t callback, void *user_data);
/**
 * @brief Add a destructive navigation row with a red title.
 * @param parent is the LVGL parent object.
 * @param symbol is the optional LVGL symbol text.
 * @param title is the primary row text.
 * @param subtitle is the optional secondary text.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created row object.
 */
lv_obj_t *app_ui_add_danger_action(lv_obj_t *parent, const char *symbol,
                                   const char *title, const char *subtitle,
                                   lv_event_cb_t callback, void *user_data);

/** @brief app_ui_add_action with a shared SVG glyph instead of a symbol. */
lv_obj_t *app_ui_add_action_image(lv_obj_t *parent, uint32_t image_id,
                                  const char *fallback_symbol,
                                  const char *title, const char *subtitle,
                                  lv_event_cb_t callback, void *user_data);
/** @brief Add an immediate command row with a shared SVG glyph. */
lv_obj_t *app_ui_add_command_image(lv_obj_t *parent, uint32_t image_id,
                                   const char *fallback_symbol,
                                   const char *title, const char *subtitle,
                                   lv_event_cb_t callback, void *user_data);
/** @brief app_ui_add_danger_action with a shared SVG glyph. */
lv_obj_t *app_ui_add_danger_action_image(lv_obj_t *parent, uint32_t image_id,
        const char *fallback_symbol,
        const char *title,
        const char *subtitle,
        lv_event_cb_t callback,
        void *user_data);
/**
 * @brief Create an equal-width button row (space-between, passive).
 * @param parent is the page content or card owning the row.
 * @param height is the row height in pixels.
 * @return Created passive row container.
 */
lv_obj_t *app_ui_button_row_create(lv_obj_t *parent, int32_t height);
/**
 * @brief Create a grow-width control button inside an app_ui_button_row.
 * @param row is an app_ui_button_row_create container.
 * @param text is the button caption.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created button.
 */
lv_obj_t *app_ui_button_create(lv_obj_t *row, const char *text,
                               lv_event_cb_t callback, void *user_data);
/**
 * @brief Create a round icon button with a 52 px minimum hit area.
 * @param parent owns the button.
 * @param image_id selects a shared 28 px glyph.
 * @param fallback_symbol is used when the resource is unavailable.
 * @param size is the desired diameter in pixels.
 * @param kind selects the surface and icon contrast.
 * @param callback handles clicks.
 * @param user_data is passed to the callback.
 * @return The button, or NULL on allocation failure.
 */
lv_obj_t *app_ui_icon_button_create(lv_obj_t *parent, uint32_t image_id,
                                    const char *fallback_symbol, int32_t size,
                                    app_ui_button_kind_t kind,
                                    lv_event_cb_t callback, void *user_data);
/**
 * @brief Replace a round button's glyph after a change of state.
 * @param button is a button created by app_ui_icon_button_create().
 * @param image_id selects a shared glyph.
 * @param fallback_symbol is the LVGL symbol fallback.
 * @param kind selects the surface and icon contrast.
 */
void app_ui_icon_button_set(lv_obj_t *button, uint32_t image_id,
                            const char *fallback_symbol, app_ui_button_kind_t kind);
/**
 * @brief Switch an app_ui_button_create button between pill variants.
 * @param button is an app_ui_button_create or sheet action button.
 * @param kind selects the secondary, primary, or danger fill.
 */
void app_ui_button_set_kind(lv_obj_t *button, app_ui_button_kind_t kind);
/**
 * @brief Add a centered action with a familiar icon to a sheet.
 * @param sheet receives the new action row.
 * @param image_id selects a shared glyph.
 * @param fallback_symbol is the LVGL symbol fallback.
 * @param kind selects the surface and icon contrast.
 * @param callback handles clicks.
 * @param user_data is passed to the callback.
 * @return The action, or NULL on allocation failure.
 */
lv_obj_t *app_ui_sheet_add_icon(lv_obj_t *sheet, uint32_t image_id,
                                const char *fallback_symbol, app_ui_button_kind_t kind,
                                lv_event_cb_t callback, void *user_data);
/**
 * @brief Replace the caption of an app_ui_button_create button.
 * @param button is an app_ui_button_create button.
 * @param text is the new caption.
 */
void app_ui_button_set_text(lv_obj_t *button, const char *text);
/**
 * @brief Create a segmented-control track (pill row, 52 px).
 * @param parent is the page content or card owning the row.
 * @return Created passive row container for app_ui_chip_create.
 */
lv_obj_t *app_ui_chip_row_create(lv_obj_t *parent);
/**
 * @brief Create a grow-width selectable chip inside an app_ui_chip_row.
 * @param row is an app_ui_chip_row_create container.
 * @param text is the chip caption.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created chip button.
 */
lv_obj_t *app_ui_chip_create(lv_obj_t *row, const char *text,
                             lv_event_cb_t callback, void *user_data);
/**
 * @brief Toggle the lifted selection state of a segmented-control chip.
 * @param chip is an app_ui_chip_create button.
 * @param selected lifts the segment onto the L3 surface when true.
 */
void app_ui_chip_set_selected(lv_obj_t *chip, bool selected);

/**
 * @brief Cancel a press once the finger leaves the control.
 *
 * Removes LV_OBJ_FLAG_PRESS_LOCK so LV_EVENT_CLICKED fires only when the
 * release point is still on the control; moving off sends LV_EVENT_PRESS_LOST
 * and the activation is dropped. Apply to every click-activated control.
 *
 * @param obj is a clickable control activated by LV_EVENT_CLICKED.
 */
void app_ui_click_only(lv_obj_t *obj);

/**
 * @brief Ignore drags that started outside a slider before LVGL moves its knob.
 * @param slider is the slider to guard.
 */
void app_ui_guard_slider(lv_obj_t *slider);

/**
 * @brief Add a launcher tile: square icon well plus centered caption.
 *
 * The caller owns the tile size: set an explicit width for a launcher grid
 * cell or leave the default height for a quick-panel tile. The caption is a
 * single DOT line so it never wraps inside the tile.
 *
 * @param parent is the grid or row that owns the tile.
 * @param image_id is the semantic image ID, or zero to use the symbol.
 * @param fallback_symbol is drawn when the image is unavailable.
 * @param label is the caption under the icon.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created tile, or NULL when allocation fails.
 */
lv_obj_t *app_ui_add_icon_tile(lv_obj_t *parent, uint32_t image_id,
                               const char *fallback_symbol, const char *label,
                               lv_event_cb_t callback, void *user_data);

/**
 * @brief Add a status pill: tinted capsule, colored dot, and caption.
 *
 * The dot and tint repeat the semantic status, so state never relies on the
 * caption color alone.
 *
 * @param parent is the LVGL parent object.
 * @param text is the caption.
 * @param status selects the semantic color pair.
 * @return Created passive pill container.
 */
lv_obj_t *app_ui_add_pill(lv_obj_t *parent, const char *text,
                          app_ui_status_t status);
/**
 * @brief Update an app_ui_add_pill caption and semantic status.
 * @param pill is an app_ui_add_pill result, or NULL.
 * @param text is the new caption.
 * @param status selects the semantic color pair.
 */
void app_ui_pill_set(lv_obj_t *pill, const char *text, app_ui_status_t status);

/**
 * @brief Add a centered empty-state block with a title and optional hint.
 * @param parent is the page content owning the state.
 * @param title is the primary line; NULL or empty renders no title.
 * @param subtitle is the optional secondary hint; NULL renders no hint.
 * @return Created container object.
 */
lv_obj_t *app_ui_add_empty_state(lv_obj_t *parent, const char *title,
                                 const char *subtitle);

/**
 * @brief Create a rounded card that groups inset rows.
 *
 * Rows added with the app_ui_group_* helpers are transparent and share the
 * group surface, giving a phone-style grouped list instead of one card per
 * row. A NULL parent returns NULL.
 */
lv_obj_t *app_ui_group_create(lv_obj_t *parent);

/**
 * @brief Append a content-sized network row with a wrapping SSID and note.
 * @param group Owning group.
 * @param ssid Full network name.
 * @param note Secondary security, signal or connection status.
 * @param status Colour role of the note.
 * @param callback Receives LV_EVENT_CLICKED.
 * @param user_data Callback context.
 * @return The row object or NULL on failure.
 */
lv_obj_t *app_ui_group_add_network(lv_obj_t *group, const char *ssid, const char *note,
                                   app_ui_status_t status, lv_event_cb_t callback, void *user_data);

/** @brief Append a tappable command row without a chevron. */
lv_obj_t *app_ui_group_add_command(lv_obj_t *group, const char *symbol,
                                   const char *title, const char *subtitle,
                                   lv_event_cb_t callback, void *user_data);
/** @brief Append a destructive navigation row with a red title. */
lv_obj_t *app_ui_group_add_danger(lv_obj_t *group, const char *symbol,
                                  const char *title, const char *subtitle,
                                  lv_event_cb_t callback, void *user_data);

/** @brief Append a tappable navigation row with a shared SVG glyph. */
lv_obj_t *app_ui_group_add_nav_image(lv_obj_t *group, uint32_t image_id,
                                     const char *fallback_symbol,
                                     const char *title, const char *subtitle,
                                     lv_event_cb_t callback, void *user_data);
/**
 * @brief Append a navigation row carrying a 72 px App icon.
 *
 * App artwork uses a larger well and is scaled to fit; callers should use this
 * variant instead of shrinking the source record into a 28 px row glyph.
 */
lv_obj_t *app_ui_group_add_app_image(lv_obj_t *group, uint32_t image_id,
                                     const char *fallback_symbol,
                                     const char *title, const char *subtitle,
                                     lv_event_cb_t callback, void *user_data);
/** @brief app_ui_group_add_command with a shared SVG glyph. */
lv_obj_t *app_ui_group_add_command_image(lv_obj_t *group, uint32_t image_id,
        const char *fallback_symbol,
        const char *title,
        const char *subtitle,
        lv_event_cb_t callback,
        void *user_data);
/** @brief app_ui_group_add_danger with a shared SVG glyph. */
lv_obj_t *app_ui_group_add_danger_image(lv_obj_t *group, uint32_t image_id,
                                        const char *fallback_symbol,
                                        const char *title,
                                        const char *subtitle,
                                        lv_event_cb_t callback,
                                        void *user_data);
/**
 * @brief Append a title + live-summary navigation row.
 * @param summary_out receives the muted summary label for later updates.
 */
lv_obj_t *app_ui_group_add_entry(lv_obj_t *group, const char *title,
                                 lv_obj_t **summary_out,
                                 lv_event_cb_t callback, void *user_data);
/**
 * @brief Append a name/value row.
 * @param value_out optionally receives the value label.
 */
lv_obj_t *app_ui_group_add_value(lv_obj_t *group, const char *name,
                                 const char *value, lv_obj_t **value_out);
/**
 * @brief Append a title/subtitle row with a trailing switch.
 * @param switch_out optionally receives the switch.
 */
lv_obj_t *app_ui_group_add_switch(lv_obj_t *group, const char *title,
                                  const char *subtitle,
                                  lv_event_cb_t callback, void *user_data,
                                  lv_obj_t **switch_out);

/**
 * @brief Add a header trailing action button.
 *
 * Each visible action takes one position in the heading row. Titles and
 * subtitles wrap in the remaining width. Toggle visibility on the returned
 * handles for mutually exclusive actions.
 *
 * @param page owns the header.
 * @param image_id is the semantic image ID, or zero for the symbol.
 * @param fallback_symbol is drawn when the image is unavailable.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created button, or NULL when the page is headerless.
 */
lv_obj_t *app_ui_page_set_action(app_ui_page_t *page, uint32_t image_id,
                                 const char *fallback_symbol,
                                 lv_event_cb_t callback, void *user_data);

/** @brief Create a full-screen input barrier for app-owned modal content. */
lv_obj_t *app_ui_modal_create(lv_obj_t *parent);

/** @brief Get a standard sheet's content panel for custom widgets. */
lv_obj_t *app_ui_sheet_panel(lv_obj_t *sheet);

/**
 * @brief Open a modal bottom sheet over a page root.
 *
 * Creates a dimming scrim plus a bottom-anchored, edge-inset card panel
 * carrying a title and an optional message. The caller adds action rows with app_ui_sheet_add_action
 * and closes the sheet with app_ui_sheet_dismiss. The scrim swallows touches so
 * the covered page receives none while the sheet is open; the panel keeps the
 * page's full-bleed opaque root intact for snapshot transitions. The scrim also
 * carries LVGL user flag 1 as a modal barrier for the app-manager pass-through
 * edge-back gate.
 *
 * @param parent is the page root that owns the sheet.
 * @param title is the sheet heading.
 * @param message is optional supporting copy; NULL renders none.
 * @return Sheet handle (the scrim), or NULL on allocation failure.
 */
lv_obj_t *app_ui_sheet_open(lv_obj_t *parent, const char *title,
                            const char *message);

/**
 * @brief Append a wrapping paragraph before a sheet's actions.
 * @param sheet is an app_ui_sheet_open or app_ui_options_open handle.
 * @param message is the text copied into the paragraph.
 * @return Created label, or NULL for empty text or on failure.
 */
lv_obj_t *app_ui_sheet_add_message(lv_obj_t *sheet, const char *message);

/**
 * @brief Open a compact list of choices with a visible return button.
 * @param parent is the owning page root.
 * @param title identifies the selection.
 * @param close handles the return button and clears the page's sheet reference.
 * @param user_data is delivered to close.
 * @return A sheet for app_ui_sheet_add_action(), or NULL on allocation failure.
 */
lv_obj_t *app_ui_options_open(lv_obj_t *parent, const char *title,
                              lv_event_cb_t close, void *user_data);


/**
 * @brief Append a full-width pill action button to a sheet.
 * @param sheet is an app_ui_sheet_open handle.
 * @param text is the action caption.
 * @param danger renders the destructive pill variant when true.
 * @param callback receives click events.
 * @param user_data is retained as LVGL event user data.
 * @return Created button, or NULL on failure.
 */
lv_obj_t *app_ui_sheet_add_action(lv_obj_t *sheet, const char *text,
                                  bool danger, lv_event_cb_t callback,
                                  void *user_data);

/**
 * @brief Close and release a sheet after its action completes.
 *
 * Hides the sheet immediately and frees it on the next UI cycle so the caller
 * never destroys an object inside its own CLICKED callback.
 *
 * Safe to call from a page unmount: deleting the owning page root first frees
 * the sheet with its tree and drops the pending dismissal, so a page that
 * dismisses and then destroys in the same teardown cannot reach freed memory.
 *
 * @param sheet is an app_ui_sheet_open handle, or NULL.
 */
void app_ui_sheet_dismiss(lv_obj_t *sheet);

/**
 * @brief Show a transient toast over a page.
 *
 * The toast is a bottom-anchored, non-modal overlay excluded from the page's
 * flex layout. It never moves page controls and ignores touch, so it cannot
 * block the controls underneath. A second call on the same page replaces the
 * current caption and restarts the dwell timer; only one toast exists per
 * page. It dismisses itself after about 2.5 seconds with a short exit
 * animation.
 *
 * @param parent is the page root (`page->root`), not the scrollable content.
 * @param text is the message; NULL or an empty string is ignored.
 * @return Toast object, or NULL when ignored or on allocation failure.
 */
lv_obj_t *app_ui_toast_show(lv_obj_t *parent, const char *text);

/**
 * @brief Create a passive circular scale with the first tick at 12 o'clock.
 * @param parent Square receiving the scale. The caller sets inset and line styles.
 * @param count Number of ticks in one revolution, at least two.
 * @param major_every Number of ticks per major division.
 * @return Unlabelled scale or NULL on failure.
 */
lv_obj_t *app_ui_round_ticks_create(lv_obj_t *parent, uint32_t count, uint32_t major_every);

/**
 * @brief Create a passive full-circle progress ring starting at 12 o'clock.
 * @param parent is the LVGL parent object.
 * @param size is the ring diameter in pixels.
 * @param width is the arc stroke width for both track and indicator.
 * @param track_color is the RGB background track color.
 * @return Created arc whose INDICATOR part carries the progress sweep.
 */
lv_obj_t *app_ui_ring_create(lv_obj_t *parent, int32_t size, int32_t width,
                             uint32_t track_color);
/**
 * @brief Add a wrapped body-text label.
 * @param parent is the LVGL parent object.
 * @param text is the body text.
 * @return Created label object.
 */
lv_obj_t *app_ui_add_body_label(lv_obj_t *parent, const char *text);
/**
 * @brief Wrap prose so no line opens with a closing mark or ends with an
 *        opening one (CJK kinsoku).
 *
 * LVGL offers no such rule, so the line breaks are decided here and the result
 * carries explicit newlines. Breaks land only where LVGL's own wrapping would
 * accept one: between CJK clusters, or at a space, never inside a Latin word.
 * @param out receives the wrapped text, always NUL terminated.
 * @param out_size is the capacity of @p out in bytes.
 * @param text is the NUL terminated prose.
 * @param font is the font the text is measured with.
 * @param letter_space is the extra advance added per glyph.
 * @param max_width is the line width in pixels; non-positive disables wrapping.
 * @return bytes written, or 0 when @p out is too small for the wrapped text or
 *         the arguments do not allow wrapping (the caller keeps the original).
 */
size_t app_ui_wrap_prose(char *out, size_t out_size, const char *text,
                         const lv_font_t *font, int32_t letter_space,
                         int32_t max_width);
/**
 * @brief Set prose on a wrapped label, breaking lines with the label's own
 *        width, font and letter spacing.
 * @param label is a label already configured with a bounded width and
 *        `LV_LABEL_LONG_WRAP`.
 * @param text is the prose; NULL or empty clears the label.
 * @param scratch is the caller's buffer for the wrapped text.
 * @param scratch_size is the capacity of @p scratch in bytes.
 */
void app_ui_set_prose_text(lv_obj_t *label, const char *text,
                           char *scratch, size_t scratch_size);
/**
 * @brief Update label text and apply a semantic status color.
 * @param label is the LVGL label to update.
 * @param text is the new label text.
 * @param status selects the semantic text color.
 */
void app_ui_set_status_text(lv_obj_t *label, const char *text,
                            app_ui_status_t status);

/**
 * @brief Update a label's text only when it differs from the current one.
 * @param label is the LVGL label to update.
 * @param text is the desired label text.
 */
void app_ui_label_set_text_if(lv_obj_t *label, const char *text);

/**
 * @brief Return a loaded theme font, falling back to the LVGL default.
 * @param id selects the theme font role.
 * @return Loaded font or LV_FONT_DEFAULT.
 */
const lv_font_t *app_ui_font(app_theme_font_id_t id);
/**
 * @brief Configure a generic object as a passive layout container.
 * @param object is the object to configure.
 * @param scrollable keeps the object a hit-testable scroll owner
 * (CLICKABLE|SCROLLABLE) when true, otherwise removes both so it never
 * intercepts taps. Scroll-chain bits are always preserved.
 */
void app_ui_make_passive(lv_obj_t *object, bool scrollable);
/** @brief Queue navigation back from an LVGL event callback. */
void app_ui_request_back(void);
/**
 * @brief Queue navigation back and report immediate admission.
 *
 * @return ESP_OK when the back request was queued; otherwise the navigation
 *         admission error so the caller can roll back one-shot exit state.
 */
esp_err_t app_ui_request_back_checked(void);
/**
 * @brief Queue navigation using an application identifier with stable storage.
 *
 * @note The identifier is copied before this function returns.
 *
 * @param app_id identifies the application to run.
 */
void app_ui_request_run(const char *app_id);
/**
 * @brief Queue navigation to one statically described application page.
 *
 * @note Both identifiers are copied before this function returns.
 *
 * @param app_id identifies the owning application.
 * @param page_id identifies the static page.
 */
void app_ui_request_open_page(const char *app_id, const char *page_id);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __APP_UI_H__ */
