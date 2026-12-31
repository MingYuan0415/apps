#ifndef __SETTINGS_APP_INTERNAL_H__
#define __SETTINGS_APP_INTERNAL_H__

#include "app_manager.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "settings_ui_common.h"
#include "connectivity_manager.h"
#include "device_link_service.h"
#include "power_service.h"
#include "sd_storage_service.h"
#include "time_service.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SETTINGS_PAGE_DISPLAY       APP_MANAGER_ID_SETTINGS_DISPLAY
#define SETTINGS_PAGE_WIFI          APP_MANAGER_ID_SETTINGS_WIFI
#define SETTINGS_PAGE_BLUETOOTH     APP_MANAGER_ID_SETTINGS_BLUETOOTH
#define SETTINGS_PAGE_HEADSET       "headset"
#define SETTINGS_PAGE_BATTERY       APP_MANAGER_ID_SETTINGS_BATTERY
#define SETTINGS_PAGE_BATTERY_USAGE "battery-usage"
#define SETTINGS_PAGE_BATTERY_DATA  "battery-data"
#define SETTINGS_PAGE_BATTERY_OPTIONS "battery-options"
#define SETTINGS_PAGE_DEVICE        "device"
#define SETTINGS_PAGE_ABOUT         "about"
#define SETTINGS_PAGE_FACTORY_RESET "factory-reset"
#define SETTINGS_PAGE_TIME          "time"
#define SETTINGS_PAGE_STORAGE       "storage"
#define SETTINGS_PAGE_KEYS          "keys"
#define SETTINGS_PAGE_KEYS_PICKER   "keys-picker"
#define SETTINGS_PAGE_SOUND         APP_MANAGER_ID_SETTINGS_SOUND

extern const app_manager_page_definition_t settings_root_page_definition;
extern const app_manager_page_definition_t settings_display_page_definition;
extern const app_manager_page_definition_t settings_bluetooth_page_definition;
extern const app_manager_page_definition_t settings_headset_page_definition;
extern const app_manager_page_definition_t settings_device_page_definition;
extern const app_manager_page_definition_t settings_battery_page_definition;
extern const app_manager_page_definition_t settings_battery_usage_definition;
extern const app_manager_page_definition_t settings_battery_data_definition;
extern const app_manager_page_definition_t settings_battery_options_definition;
extern const app_manager_page_definition_t settings_about_page_definition;
extern const app_manager_page_definition_t settings_time_page_definition;
extern const app_manager_page_definition_t settings_storage_page_definition;
extern const app_manager_page_definition_t settings_sound_page_definition;

#endif /* __SETTINGS_APP_INTERNAL_H__ */
