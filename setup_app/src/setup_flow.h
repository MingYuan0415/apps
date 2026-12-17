#ifndef __SETUP_FLOW_H__
#define __SETUP_FLOW_H__

#include "app_manager.h"
#include "connectivity_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETUP_ROOT "root"
#define SETUP_PHONE "provisioning"
#define SETUP_WIFI "wifi"

extern const app_manager_page_definition_t setup_root_definition;
extern const app_manager_page_definition_t setup_phone_definition;
extern const app_manager_page_definition_t setup_wifi_definition;

/**
 * @brief Check the current IPv4 link against the persisted selection.
 * @param status Latest manager snapshot.
 * @return True when this connection can complete setup.
 */
bool setup_flow_connected(const connectivity_manager_status_snapshot_t *status);

/**
 * @brief Check whether the current link came from a different saved network.
 * @param status Latest manager snapshot.
 * @return True when the foreground connection used a fallback.
 */
bool setup_flow_fallback(const connectivity_manager_status_snapshot_t *status);

/**
 * @brief Queue a page change within the wizard.
 * @param page_id Static destination.
 * @return Navigation admission result.
 */
esp_err_t setup_flow_open(const char *page_id);

#ifdef __cplusplus
}
#endif
#endif
