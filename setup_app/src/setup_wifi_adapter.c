#include "setup_wifi_adapter.h"

#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(bool) == 1U, "snapshot boolean validation requires bytes");
_Static_assert(sizeof(connectivity_manager_status_snapshot_t) <=
               EVENT_BUS_MAX_UI_PAYLOAD_SIZE,
               "connectivity status exceeds the event-bus envelope");

static bool _setup_wifi_adapter_terminal_result(esp_err_t result)
{
    return result == ESP_OK || result == ESP_ERR_NOT_FOUND ||
           result == ESP_ERR_INVALID_STATE || result == ESP_ERR_INVALID_ARG;
}

static bool _setup_wifi_adapter_status_bools_valid(const void *payload)
{
    const uint8_t *bytes = payload;
    return bytes[offsetof(connectivity_manager_status_snapshot_t,
                          available)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          radio_available)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          saved_profile)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          profile_persisted)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          wifi_enabled)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          manual_hold)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          radio_idle_timeout)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          recovery_waiting)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          recovery_closing)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          operation_canceled)] <= 1U &&
           bytes[offsetof(connectivity_manager_status_snapshot_t,
                          operation_complete)] <= 1U;
}

static bool _setup_wifi_adapter_status_valid(
    const connectivity_manager_status_snapshot_t *snapshot)
{
    return snapshot->generation != 0U &&
           (!snapshot->operation_complete || snapshot->operation_id != 0U) &&
           snapshot->state >= CONNECTIVITY_MANAGER_STATE_OFFLINE &&
           snapshot->state <= CONNECTIVITY_MANAGER_STATE_SUSPENDED &&
           snapshot->failure >= CONNECTIVITY_MANAGER_FAILURE_NONE &&
           snapshot->failure <= CONNECTIVITY_MANAGER_FAILURE_INTERNAL &&
           memchr(snapshot->ssid, '\0', sizeof(snapshot->ssid)) != NULL &&
           memchr(snapshot->requested_ssid, '\0', sizeof(snapshot->requested_ssid)) != NULL &&
           memchr(snapshot->attempt_ssid, '\0', sizeof(snapshot->attempt_ssid)) != NULL &&
           memchr(snapshot->connected_ssid, '\0', sizeof(snapshot->connected_ssid)) != NULL;
}

static void _setup_wifi_adapter_accept_status(
    setup_wifi_adapter_t *adapter,
    const connectivity_manager_status_snapshot_t *snapshot)
{
    const bool exact_operation = adapter->operation_id != 0U &&
                                 snapshot->operation_id == adapter->operation_id;
    if (snapshot->generation > adapter->last_status_generation)
    {
        adapter->last_status_generation = snapshot->generation;
    }
    else if (!exact_operation || !snapshot->operation_complete)
    {
        return;
    }
    if (exact_operation && snapshot->operation_complete)
    {
        adapter->operation_id = 0U;
    }
    adapter->status(snapshot, exact_operation ? SETUP_WIFI_STATUS_OPERATION :
                    SETUP_WIFI_STATUS_GLOBAL, adapter->user_data);
}

static void _setup_wifi_adapter_status_event(
    event_bus_msg_id_t message_id, uint32_t subtype,
    const void *payload, size_t payload_size, void *user_data)
{
    setup_wifi_adapter_t *adapter = user_data;
    if (adapter == NULL || message_id != CONNECTIVITY_MANAGER_MSG ||
            subtype != CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT ||
            payload == NULL ||
            payload_size != sizeof(connectivity_manager_status_snapshot_t) ||
            !_setup_wifi_adapter_status_bools_valid(payload))
    {
        return;
    }
    connectivity_manager_status_snapshot_t snapshot;
    memcpy(&snapshot, payload, sizeof(snapshot));
    if (snapshot.operation_complete && snapshot.operation_id != adapter->operation_id)
    {
        if (connectivity_manager_get_status(&snapshot) != ESP_OK ||
                !_setup_wifi_adapter_status_bools_valid(&snapshot))
        {
            return;
        }
        snapshot.operation_id = 0U;
        snapshot.operation_complete = false;
        snapshot.operation_canceled = false;
    }
    if (_setup_wifi_adapter_status_valid(&snapshot))
    {
        _setup_wifi_adapter_accept_status(adapter, &snapshot);
    }
}

esp_err_t setup_wifi_adapter_reconnect_saved(setup_wifi_adapter_t *adapter, const char *ssid)
{
    if (ssid == NULL || ssid[0] == '\0')
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!setup_wifi_adapter_is_open(adapter) ||
            setup_wifi_adapter_has_operation(adapter))
    {
        return ESP_ERR_INVALID_STATE;
    }
    connectivity_manager_operation_id_t operation_id = 0U;
    esp_err_t result = connectivity_manager_request_connect_network(ssid, strlen(ssid), &operation_id);
    if (result == ESP_OK && operation_id == 0U)
    {
        result = ESP_ERR_INVALID_RESPONSE;
    }
    if (result == ESP_OK)
    {
        adapter->operation_id = operation_id;
    }
    return result;
}

esp_err_t setup_wifi_adapter_open(
    setup_wifi_adapter_t *adapter,
    setup_wifi_status_cb_t callback,
    void *user_data)
{
    if (adapter == NULL || callback == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (adapter->operation_id != 0U ||
            adapter->status_subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        return ESP_ERR_INVALID_STATE;
    }
    memset(adapter, 0, sizeof(*adapter));
    adapter->status = callback;
    adapter->user_data = user_data;
    esp_err_t result = event_bus_subscribe(
                           CONNECTIVITY_MANAGER_MSG,
                           CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT,
                           _setup_wifi_adapter_status_event, adapter,
                           EVENT_BUS_DISPATCH_UI,
                           &adapter->status_subscription);
    connectivity_manager_status_snapshot_t status;
    if (result == ESP_OK)
    {
        result = connectivity_manager_get_status(&status);
    }
    if (result == ESP_OK &&
            (!_setup_wifi_adapter_status_bools_valid(&status) ||
             !_setup_wifi_adapter_status_valid(&status)))
    {
        result = ESP_ERR_INVALID_RESPONSE;
    }
    if (result == ESP_OK)
    {
        adapter->last_status_generation = status.generation;
        callback(&status, SETUP_WIFI_STATUS_GLOBAL, user_data);
    }
    else
    {
        (void)setup_wifi_adapter_close(adapter);
    }
    return result;
}

esp_err_t setup_wifi_adapter_cancel(setup_wifi_adapter_t *adapter)
{
    if (!setup_wifi_adapter_is_open(adapter))
    {
        return ESP_ERR_INVALID_STATE;
    }
    return setup_wifi_adapter_has_operation(adapter) ?
           connectivity_manager_cancel(adapter->operation_id) :
           ESP_ERR_NOT_FOUND;
}

esp_err_t setup_wifi_adapter_close(setup_wifi_adapter_t *adapter)
{
    if (adapter == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (adapter->operation_id != 0U)
    {
        const esp_err_t result = connectivity_manager_cancel(adapter->operation_id);
        if (!_setup_wifi_adapter_terminal_result(result))
        {
            return result;
        }
        adapter->operation_id = 0U;
    }
    if (adapter->status_subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        const esp_err_t result = event_bus_unsubscribe(adapter->status_subscription);
        if (!_setup_wifi_adapter_terminal_result(result))
        {
            return result;
        }
    }
    memset(adapter, 0, sizeof(*adapter));
    return ESP_OK;
}

bool setup_wifi_adapter_is_open(const setup_wifi_adapter_t *adapter)
{
    return adapter != NULL &&
           adapter->status_subscription != EVENT_BUS_SUB_HANDLE_INVALID;
}

bool setup_wifi_adapter_has_operation(const setup_wifi_adapter_t *adapter)
{
    return adapter != NULL && adapter->operation_id != 0U;
}
