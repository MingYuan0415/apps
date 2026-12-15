#ifndef __SETTINGS_WIFI_SETTLE_H__
#define __SETTINGS_WIFI_SETTLE_H__

#include "connectivity_manager.h"

/** @brief Indices for the two disjoint network sections. */
typedef struct settings_wifi_list
{
    uint8_t nearby;
    uint8_t remaining;
    uint8_t saved_index[CONNECTIVITY_MANAGER_MAX_SCAN_RECORDS];
    uint8_t connected_index;
} settings_wifi_list_t;

/** @brief Return the shared settings summary for a manager snapshot. */
const char *settings_wifi_summary(const connectivity_manager_status_snapshot_t *status);

/** @brief Return a recoverable connection failure description. */
const char *settings_wifi_failure(connectivity_manager_failure_t failure);
const char *settings_wifi_link_warning(const connectivity_manager_status_snapshot_t *status,
                                       bool connection_terminal);

/** @brief Match by SSID and security without trusting old scan saved flags. */
settings_wifi_list_t settings_wifi_merge(const connectivity_manager_scan_snapshot_t *scan,
        const connectivity_manager_profile_snapshot_t *profiles,
        const char *connected,
        connectivity_manager_security_t security);

#endif
