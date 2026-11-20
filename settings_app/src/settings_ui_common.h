#ifndef __SETTINGS_UI_COMMON_H__
#define __SETTINGS_UI_COMMON_H__

#include "app_ui.h"
#include "app_ui_theme.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Add one compact status-index row to a settings group.
 *
 * The row is a 52 px touch target with an optional 24 px glyph, a one-line
 * title, an optional status pill and a chevron. It keeps the group divider
 * rhythm used by app_ui groups.
 *
 * @param group is the owning app_ui group.
 * @param image_id is an APP_IMAGE_* id, or 0 to use fallback_symbol.
 * @param fallback_symbol is used when the image is not staged.
 * @param title is the row name.
 * @param pill_out receives the pill object, or NULL when no pill is wanted.
 * @param status is the initial pill state.
 * @param callback receives LV_EVENT_CLICKED when the row is activated.
 * @param user_data is passed to callback.
 * @return the row object.
 */
lv_obj_t *settings_ui_add_status_index_row(lv_obj_t *group, uint32_t image_id,
        const char *fallback_symbol,
        const char *title,
        lv_obj_t **pill_out,
        app_ui_status_t status,
        lv_event_cb_t callback,
        void *user_data);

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
 * @brief Add a control-center style level row: icon, capsule fader, value.
 *
 * The row is a 68 px capsule with a 44 px track, an invisible knob and a
 * fixed-width right-aligned percentage label.
 *
 * @param parent receives the row.
 * @param image_id is an APP_IMAGE_* id, or 0 to use fallback_symbol.
 * @param fallback_symbol is used when the image is not staged.
 * @param accent is the filled track colour.
 * @param minimum is the slider minimum.
 * @param maximum is the slider maximum.
 * @param value is the initial value.
 * @param callback receives VALUE_CHANGED, RELEASED and PRESS_LOST, or NULL
 *                 for a display-only slider.
 * @param user_data is passed to callback.
 * @param slider_out receives the slider object.
 * @param value_out receives the percentage label.
 * @return the row object.
 */
lv_obj_t *settings_ui_add_level_row(lv_obj_t *parent, uint32_t image_id,
                                    const char *fallback_symbol,
                                    uint32_t accent,
                                    int32_t minimum, int32_t maximum,
                                    int32_t value,
                                    lv_event_cb_t callback, void *user_data,
                                    lv_obj_t **slider_out,
                                    lv_obj_t **value_out);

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

/**
 * @brief Add one network row inside a settings group.
 *
 * SSID is the primary identifier and wraps; the note is the secondary line.
 * The row grows to its content height and never truncates the SSID.
 *
 * @param group is the owning app_ui group.
 * @param ssid is the network name.
 * @param note is the security/signal/current state line.
 * @param status colours the note.
 * @param callback receives LV_EVENT_CLICKED.
 * @param user_data is passed to callback and installed as the row user data.
 * @return the row object.
 */
lv_obj_t *settings_ui_add_network_row(lv_obj_t *group, const char *ssid,
                                      const char *note,
                                      app_ui_status_t status,
                                      lv_event_cb_t callback,
                                      void *user_data);

#endif /* __SETTINGS_UI_COMMON_H__ */
