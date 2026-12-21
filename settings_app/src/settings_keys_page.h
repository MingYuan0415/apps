#ifndef __SETTINGS_KEYS_PAGE_H__
#define __SETTINGS_KEYS_PAGE_H__

#include "app_manager.h"

/** @brief Reset the remembered key tab when Settings is entered afresh. */
void settings_keys_reset_selection(void);

extern const app_manager_page_definition_t settings_keys_page_definition;
extern const app_manager_page_definition_t settings_keys_picker_page_definition;

#endif /* __SETTINGS_KEYS_PAGE_H__ */
