#include "app_wifi_settle.h"

#include <string.h>

const char *app_wifi_summary(const connectivity_manager_status_snapshot_t *status)
{
    if (!status->available || status->state == CONNECTIVITY_MANAGER_STATE_OFFLINE)
    {
        return "不可用";
    }
    if (!status->wifi_enabled || status->manual_hold)
    {
        return status->radio_idle_timeout ? "已自动关闭" : "已关闭";
    }
    switch (status->state)
    {
    case CONNECTIVITY_MANAGER_STATE_IP_READY:
        if (status->ipv4_address == 0U)
        {
            return "正在获取 IP 地址";
        }
        return status->profile_persisted ? "已连接" : "已连接未保存";
    case CONNECTIVITY_MANAGER_STATE_CONNECTING:
        return "连接中";
    case CONNECTIVITY_MANAGER_STATE_WAITING_IP:
        return "正在获取 IP 地址";
    case CONNECTIVITY_MANAGER_STATE_SCANNING:
        return "正在搜索网络";
    case CONNECTIVITY_MANAGER_STATE_RETRY_WAIT:
        return "等待重新连接";
    default:
        return status->failure == CONNECTIVITY_MANAGER_FAILURE_NONE ? "未连接" : "连接失败";
    }
}

const char *app_wifi_link_warning(const connectivity_manager_status_snapshot_t *status,
                                  bool connection_terminal)
{
    const bool linked = status->state == CONNECTIVITY_MANAGER_STATE_IP_READY && status->ipv4_address != 0U;
    if (status->failure == CONNECTIVITY_MANAGER_FAILURE_STORAGE && status->last_error == ESP_ERR_NO_MEM &&
            status->profile_count >= CONNECTIVITY_MANAGER_MAX_PROFILES)
    {
        return linked && !status->profile_persisted ? "已连接但未保存，列表已满\n请在设置中删除旧网络" :
               "网络列表已满\n请在设置中删除旧网络";
    }
    if (!linked)
    {
        return NULL;
    }
    if (!status->profile_persisted)
    {
        return "已连接，但未保存此网络";
    }
    if (!connection_terminal || status->operation_canceled || status->failure != CONNECTIVITY_MANAGER_FAILURE_STORAGE)
    {
        return NULL;
    }
    return strcmp(status->ssid, status->connected_ssid) == 0 ?
           "已连接，但设置未保存" : "已连接，但默认网络未更新";
}

const char *app_wifi_failure(connectivity_manager_failure_t failure)
{
    switch (failure)
    {
    case CONNECTIVITY_MANAGER_FAILURE_AUTHENTICATION:
        return "认证失败，请检查密码";
    case CONNECTIVITY_MANAGER_FAILURE_AP_NOT_FOUND:
        return "未找到网络，请重新扫描";
    case CONNECTIVITY_MANAGER_FAILURE_ASSOCIATION_TIMEOUT:
        return "连接超时，请重试";
    case CONNECTIVITY_MANAGER_FAILURE_DHCP_TIMEOUT:
        return "获取 IP 地址超时";
    case CONNECTIVITY_MANAGER_FAILURE_LINK_LOST:
        return "连接中断，请重试";
    case CONNECTIVITY_MANAGER_FAILURE_RADIO_UNAVAILABLE:
        return "Wi-Fi 不可用";
    case CONNECTIVITY_MANAGER_FAILURE_STORAGE:
        return "保存失败";
    default:
        return "连接失败，请重试";
    }
}

app_wifi_list_t app_wifi_merge(const connectivity_manager_scan_snapshot_t *scan,
                               const connectivity_manager_profile_snapshot_t *profiles,
                               const char *connected,
                               connectivity_manager_security_t security)
{
    app_wifi_list_t list = { .connected_index = UINT8_MAX };
    memset(list.saved_index, UINT8_MAX, sizeof(list.saved_index));
    list.remaining = (uint8_t)((1U << profiles->count) - 1U);
    for (uint8_t index = 0U; index < profiles->count; ++index)
    {
        const connectivity_manager_profile_info_t *profile = &profiles->profiles[index];
        if (profile->security == security && strcmp(profile->ssid, connected) == 0)
        {
            list.connected_index = index;
            list.remaining &= ~(1U << index);
        }
    }
    for (uint8_t row = 0U; row < scan->record_count; ++row)
    {
        const connectivity_manager_scan_record_t *record = &scan->records[row];
        if (record->security == security && strcmp(record->ssid, connected) == 0)
        {
            continue;
        }
        list.nearby |= 1U << row;
        for (uint8_t index = 0U; index < profiles->count; ++index)
        {
            const connectivity_manager_profile_info_t *profile = &profiles->profiles[index];
            if (profile->security == record->security && strcmp(profile->ssid, record->ssid) == 0)
            {
                list.saved_index[row] = index;
                list.remaining &= ~(1U << index);
                break;
            }
        }
    }
    return list;
}
