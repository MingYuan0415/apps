#ifndef __SETTINGS_UI_COMMON_H__
#define __SETTINGS_UI_COMMON_H__

#include "app_ui.h"
#include "app_ui_theme.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Open a settings page on a click.
 * @param event carries the static page ID as user data.
 */
void settings_ui_open_page_event(lv_event_t *event);

/**
 * @brief Add a compact settings link with a trailing value.
 *
 * @param group is the owning app_ui group.
 * @param image_id is an APP_IMAGE_* id, or 0 to use fallback_symbol.
 * @param fallback_symbol is used when the image is not staged.
 * @param title is the row name.
 * @param page_id is the static destination page ID.
 * @return The value label.
 */
lv_obj_t *settings_ui_add_link(lv_obj_t *group, uint32_t image_id,
                               const char *fallback_symbol, const char *title,
                               const char *page_id);

/**
 * @brief Add a value row that grows to show full external text.
 * @param group owns the row.
 * @param title is the field name.
 * @param text is the initial value.
 * @return The value label.
 */
lv_obj_t *settings_ui_add_detail(lv_obj_t *group, const char *title, const char *text);

/**
 * @brief Add a page-level readout: caption plus one large value.
 * @param parent receives the readout.
 * @param caption is the small label above the value.
 * @param value_out receives the value label.
 * @return the readout container.
 */
lv_obj_t *settings_ui_add_readout(lv_obj_t *parent, const char *caption,
                                  lv_obj_t **value_out);

/**
 * @brief Add a single navigation target with a prominent live value.
 * @param parent receives the readout.
 * @param level identifies the full-screen system task.
 * @param value_out receives the percentage label.
 * @param meter_out receives the passive level indicator.
 * @return The complete clickable entry.
 */
lv_obj_t *settings_ui_add_level_entry(lv_obj_t *parent, app_manager_level_t level,
                                      lv_obj_t **value_out, lv_obj_t **meter_out);

/**
 * @brief Add a 60 px segmented-control track whose chips are 52 px tall.
 * @param parent receives the track.
 * @return the track object.
 */
lv_obj_t *settings_ui_add_segmented_row(lv_obj_t *parent);

/**
 * @brief Add a thin horizontal meter.
 * @param parent receives the meter.
 * @param color is the filled indicator colour.
 * @return the bar object.
 */
lv_obj_t *settings_ui_add_meter(lv_obj_t *parent, uint32_t color);

/**
 * @brief Set a meter value clamped to 0..100.
 */
void settings_ui_meter_set(lv_obj_t *meter, int32_t percent);

#endif /* __SETTINGS_UI_COMMON_H__ */
