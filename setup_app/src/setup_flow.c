#include "setup_flow.h"

#include <string.h>

bool setup_flow_connected(const connectivity_manager_status_snapshot_t *status)
{
    return status->available && status->wifi_enabled && !status->manual_hold &&
           status->state == CONNECTIVITY_MANAGER_STATE_IP_READY && status->ipv4_address != 0U &&
           status->profile_persisted && status->connected_ssid[0] != '\0' &&
           strcmp(status->connected_ssid, status->ssid) == 0 &&
           status->failure != CONNECTIVITY_MANAGER_FAILURE_STORAGE;
}

bool setup_flow_fallback(const connectivity_manager_status_snapshot_t *status)
{
    return status->link_operation_id != 0U && status->requested_ssid[0] != '\0' &&
           strcmp(status->connected_ssid, status->requested_ssid) != 0;
}

esp_err_t setup_flow_open(const char *page_id)
{
    const app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_SETUP,
        .page_id = page_id,
    };
    return app_manager_navigate_async(&request, NULL, NULL);
}
