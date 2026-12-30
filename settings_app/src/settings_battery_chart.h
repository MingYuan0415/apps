#ifndef __SETTINGS_BATTERY_CHART_H__
#define __SETTINGS_BATTERY_CHART_H__

#include "settings_app_internal.h"
#include "battery_service.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Live LVGL chart. The owning Page retains the report and display state. */
typedef struct settings_battery_chart
{
    battery_usage_t *report;
    lv_obj_t *plot;
    lv_obj_t *hint;
    lv_obj_t *left;
    lv_obj_t *middle;
    lv_obj_t *right;
    bool available;
    bool weekly;
    bool power;
    bool previous;
    int day;
    int point;
} settings_battery_chart_t;

/**
 * @brief Create a trend preview or a full chart with a time axis.
 * @param chart Page-owned chart state.
 * @param parent Card containing the plot and labels.
 * @param height Plot height in pixels.
 * @param preview Omit the time axis for the overview card.
 */
void settings_battery_chart_create(settings_battery_chart_t *chart, lv_obj_t *parent, int height, bool preview);

/**
 * @brief Fetch a coherent snapshot, preserving gaps and the current selection.
 * @param chart Chart to update.
 * @return True when the selected report is available.
 */
bool settings_battery_chart_refresh(settings_battery_chart_t *chart);

/**
 * @brief Free the chart report after the owning page is destroyed.
 * @param chart Chart whose report is no longer referenced by LVGL.
 */
void settings_battery_chart_release(settings_battery_chart_t *chart);

/**
 * @brief Small passive single-line label, positioned by its caller.
 * @param parent Containing object.
 * @param text Initial text.
 * @param role Theme font role.
 * @param color RGB text color.
 * @return New label.
 */
lv_obj_t *settings_battery_label(lv_obj_t *parent, const char *text, app_theme_font_id_t role, uint32_t color);

/**
 * @brief Grouped action surface with matching press feedback.
 * @param parent Containing object.
 * @param height Card height in pixels.
 * @param click Click handler or NULL for a passive card.
 * @param data Callback data.
 * @return New card.
 */
lv_obj_t *settings_battery_card(lv_obj_t *parent, int height, lv_event_cb_t click, void *data);

#ifdef __cplusplus
}
#endif

#endif
