#include "settings_wifi_settle.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    connectivity_manager_status_snapshot_t status = {.available = true,
                                                     .state = CONNECTIVITY_MANAGER_STATE_IDLE, .radio_idle_timeout = true
                                                    };
    assert(strcmp(settings_wifi_summary(&status), "已自动关闭") == 0);
    status.wifi_enabled = true;
    status.state = CONNECTIVITY_MANAGER_STATE_RETRY_WAIT;
    assert(strcmp(settings_wifi_summary(&status), "等待重新连接") == 0);
    status.state = CONNECTIVITY_MANAGER_STATE_IP_READY;
    assert(strcmp(settings_wifi_summary(&status), "已连接") != 0);
    status.ipv4_address = 1U;
    assert(strcmp(settings_wifi_summary(&status), "已连接") == 0);
    status.failure = CONNECTIVITY_MANAGER_FAILURE_STORAGE;
    strcpy(status.ssid, "Work");
    strcpy(status.connected_ssid, "Home");
    assert(strcmp(settings_wifi_link_warning(&status, false), "已连接，但未保存此网络") == 0);
    status.profile_persisted = true;
    assert(strcmp(settings_wifi_link_warning(&status, true), "已连接，但默认网络未更新") == 0);
    assert(settings_wifi_link_warning(&status, false) == NULL);
    strcpy(status.ssid, "Home");
    assert(strcmp(settings_wifi_link_warning(&status, true), "已连接，但设置未保存") == 0);
    status.operation_canceled = true;
    assert(settings_wifi_link_warning(&status, true) == NULL);
    status.operation_canceled = false;
    status.ipv4_address = 0U;
    assert(settings_wifi_link_warning(&status, true) == NULL);
    connectivity_manager_profile_snapshot_t profiles = {.count = 3U, .profiles = {
            {.ssid = "Home", .security = CONNECTIVITY_MANAGER_SECURITY_PERSONAL},
            {.ssid = "Work"}, {.ssid = "Hidden"}
        }
    };
    connectivity_manager_scan_snapshot_t scan = {.record_count = 3U, .records = {
            {.ssid = "Home", .security = CONNECTIVITY_MANAGER_SECURITY_PERSONAL},
            {.ssid = "Home", .saved = true}, {.ssid = "Work"}
        }
    };
    settings_wifi_list_t list = settings_wifi_merge(&scan, &profiles, "Home",
        CONNECTIVITY_MANAGER_SECURITY_PERSONAL);
    assert(list.connected_index == 0U && list.nearby == 6U && list.remaining == 4U);
    assert(list.saved_index[1] == UINT8_MAX && list.saved_index[2] == 1U);
    scan.record_count = 0U;
    list = settings_wifi_merge(&scan, &profiles, "", CONNECTIVITY_MANAGER_SECURITY_OPEN);
    assert(list.nearby == 0U && list.remaining == 7U && list.connected_index == UINT8_MAX);
    return 0;
}
