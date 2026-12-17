#ifndef __APP_WIFI_SETTLE_H__
#define __APP_WIFI_SETTLE_H__

#include "connectivity_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Indices for the two disjoint network sections. */
typedef struct app_wifi_list
{
    uint8_t nearby;
    uint8_t remaining;
    uint8_t saved_index[CONNECTIVITY_MANAGER_MAX_SCAN_RECORDS];
    uint8_t connected_index;
} app_wifi_list_t;

/** @brief Return the Wi-Fi summary for a manager snapshot. */
const char *app_wifi_summary(const connectivity_manager_status_snapshot_t *status);

/** @brief Return a recoverable connection failure description. */
const char *app_wifi_failure(connectivity_manager_failure_t failure);

/**
 * @brief Describe a profile storage warning without substituting the selected network for the link.
 * @param status Current connectivity snapshot.
 * @param connection_terminal Include selection and policy errors from a connection attempt.
 * @return Warning text, or NULL when no warning applies.
 */
const char *app_wifi_link_warning(const connectivity_manager_status_snapshot_t *status,
                                  bool connection_terminal);

/** @brief Match by SSID and security without trusting old scan saved flags. */
app_wifi_list_t app_wifi_merge(const connectivity_manager_scan_snapshot_t *scan,
                               const connectivity_manager_profile_snapshot_t *profiles,
                               const char *connected,
                               connectivity_manager_security_t security);

#ifdef __cplusplus
}
#endif
#endif
