#include "setup_wifi_adapter.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef struct test_observer
{
    unsigned callbacks;
    setup_wifi_status_scope_t scope;
    connectivity_manager_status_snapshot_t status;
} test_observer_t;

static event_bus_cb_t s_subscriber;
static void *s_subscriber_context;
static connectivity_manager_status_snapshot_t s_status;
static connectivity_manager_operation_id_t s_next_operation;
static connectivity_manager_operation_id_t s_canceled_operation;
static esp_err_t s_cancel_result;

EVENT_BUS_DEFINE_ID(CONNECTIVITY_MANAGER_MSG);

esp_err_t event_bus_subscribe(
    event_bus_msg_id_t message_id, uint32_t subtype,
    event_bus_cb_t subscriber, void *user_data,
    event_bus_dispatch_context_t dispatch, event_bus_sub_handle_t *handle)
{
    assert(message_id == CONNECTIVITY_MANAGER_MSG);
    assert(subtype == CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT);
    assert(dispatch == EVENT_BUS_DISPATCH_UI);
    assert(subscriber != NULL && handle != NULL);
    s_subscriber = subscriber;
    s_subscriber_context = user_data;
    *handle = 1U;
    return ESP_OK;
}

esp_err_t event_bus_unsubscribe(event_bus_sub_handle_t handle)
{
    assert(handle == 1U);
    s_subscriber = NULL;
    s_subscriber_context = NULL;
    return ESP_OK;
}

esp_err_t connectivity_manager_get_status(
    connectivity_manager_status_snapshot_t *status)
{
    *status = s_status;
    return ESP_OK;
}

esp_err_t connectivity_manager_request_connect_network(const char *ssid, size_t length,
        connectivity_manager_operation_id_t *operation_id)
{
    assert(length == strlen("saved") && strcmp(ssid, "saved") == 0);
    *operation_id = s_next_operation++;
    return ESP_OK;
}

esp_err_t connectivity_manager_cancel(
    connectivity_manager_operation_id_t operation_id)
{
    s_canceled_operation = operation_id;
    return s_cancel_result;
}

static void _status_callback(
    const connectivity_manager_status_snapshot_t *status,
    setup_wifi_status_scope_t scope,
    void *user_data)
{
    test_observer_t *observer = user_data;
    ++observer->callbacks;
    observer->scope = scope;
    observer->status = *status;
}

static void _reset(void)
{
    memset(&s_status, 0, sizeof(s_status));
    s_status.generation = 1U;
    s_status.available = true;
    s_status.radio_available = true;
    s_status.state = CONNECTIVITY_MANAGER_STATE_IDLE;
    s_status.failure = CONNECTIVITY_MANAGER_FAILURE_NONE;
    s_status.last_error = ESP_OK;
    s_next_operation = 10U;
    s_canceled_operation = 0U;
    s_cancel_result = ESP_OK;
    s_subscriber = NULL;
    s_subscriber_context = NULL;
}

static void _emit_payload(const void *payload, size_t size)
{
    assert(s_subscriber != NULL);
    s_subscriber(CONNECTIVITY_MANAGER_MSG,
                 CONNECTIVITY_MANAGER_MSG_SUB_TYPE_STATUS_SNAPSHOT,
                 payload, size, s_subscriber_context);
}

static void _emit(const connectivity_manager_status_snapshot_t *status)
{
    _emit_payload(status, sizeof(*status));
}

static void _open(setup_wifi_adapter_t *adapter, test_observer_t *observer)
{
    memset(adapter, 0, sizeof(*adapter));
    assert(setup_wifi_adapter_open(adapter, _status_callback, observer) == ESP_OK);
    assert(observer->callbacks == 1U);
    assert(observer->scope == SETUP_WIFI_STATUS_GLOBAL);
}

static void _test_saved_network_operations(void)
{
    test_observer_t observer = {0};
    setup_wifi_adapter_t adapter;
    _open(&adapter, &observer);

    assert(setup_wifi_adapter_reconnect_saved(&adapter, "") == ESP_ERR_INVALID_ARG);
    assert(setup_wifi_adapter_reconnect_saved(&adapter, "saved") == ESP_OK);
    assert(setup_wifi_adapter_has_operation(&adapter));
    assert(setup_wifi_adapter_reconnect_saved(&adapter, "saved") == ESP_ERR_INVALID_STATE);

    connectivity_manager_status_snapshot_t terminal = s_status;
    terminal.generation = 2U;
    terminal.operation_id = 10U;
    terminal.operation_complete = true;
    terminal.state = CONNECTIVITY_MANAGER_STATE_IP_READY;
    memcpy(terminal.ssid, "saved", sizeof("saved"));
    _emit(&terminal);
    assert(observer.callbacks == 2U);
    assert(observer.scope == SETUP_WIFI_STATUS_OPERATION);
    assert(!setup_wifi_adapter_has_operation(&adapter));

    assert(setup_wifi_adapter_reconnect_saved(&adapter, "saved") == ESP_OK);
    assert(setup_wifi_adapter_cancel(&adapter) == ESP_OK);
    assert(s_canceled_operation == 11U);
    terminal.generation = 3U;
    terminal.operation_id = 11U;
    terminal.operation_complete = true;
    terminal.last_error = ESP_ERR_NOT_FINISHED;
    _emit(&terminal);
    assert(observer.scope == SETUP_WIFI_STATUS_OPERATION);

    assert(setup_wifi_adapter_close(&adapter) == ESP_OK);
}

static void _test_old_operation_terminal_is_filtered(void)
{
    test_observer_t observer = {0};
    setup_wifi_adapter_t adapter;
    _open(&adapter, &observer);
    assert(setup_wifi_adapter_reconnect_saved(&adapter, "saved") == ESP_OK);

    connectivity_manager_status_snapshot_t old = s_status;
    old.generation = 2U;
    old.operation_id = 99U;
    old.operation_complete = true;
    _emit(&old);
    assert(observer.callbacks == 1U);
    assert(setup_wifi_adapter_has_operation(&adapter));
    assert(setup_wifi_adapter_close(&adapter) == ESP_OK);
    assert(s_canceled_operation == 10U);
}

static void _test_external_status_and_late_terminal(void)
{
    test_observer_t observer = {0};
    setup_wifi_adapter_t adapter;
    _open(&adapter, &observer);
    assert(setup_wifi_adapter_reconnect_saved(&adapter, "saved") == ESP_OK);
    connectivity_manager_status_snapshot_t local = s_status;
    connectivity_manager_status_snapshot_t old = s_status;
    old.operation_complete = true;
    old.operation_id = 99U;
    old.generation = 3U;
    old.state = CONNECTIVITY_MANAGER_STATE_IP_READY;
    old.ipv4_address = 15U;
    memcpy(old.connected_ssid, "Home", sizeof("Home"));
    s_status = old;
    _emit(&old);
    assert(observer.callbacks == 2U && observer.scope == SETUP_WIFI_STATUS_GLOBAL);
    assert(observer.status.ipv4_address == 15U);
    assert(setup_wifi_adapter_has_operation(&adapter));
    s_cancel_result = ESP_ERR_NO_MEM;
    assert(setup_wifi_adapter_close(&adapter) == ESP_ERR_NO_MEM);
    assert(setup_wifi_adapter_is_open(&adapter));
    assert(setup_wifi_adapter_has_operation(&adapter));
    assert(s_canceled_operation == 10U);
    local.generation = 2U;
    local.operation_id = adapter.operation_id;
    local.operation_complete = true;
    local.operation_canceled = true;
    local.last_error = ESP_ERR_NOT_FINISHED;
    _emit(&local);
    assert(observer.callbacks == 3U && observer.scope == SETUP_WIFI_STATUS_OPERATION);
    assert(observer.status.last_error == ESP_ERR_NOT_FINISHED);
    assert(!setup_wifi_adapter_has_operation(&adapter));
    assert(adapter.last_status_generation == 3U);
    _emit(&local);
    assert(observer.callbacks == 3U);
    assert(setup_wifi_adapter_close(&adapter) == ESP_OK);
    assert(!setup_wifi_adapter_is_open(&adapter));
}

static void _test_unaligned_valid_payload(void)
{
    test_observer_t observer = {0};
    setup_wifi_adapter_t adapter;
    _open(&adapter, &observer);

    connectivity_manager_status_snapshot_t status = s_status;
    status.generation = 2U;
    status.state = CONNECTIVITY_MANAGER_STATE_IP_READY;
    status.ipv4_address = 0x0100007FU;
    memcpy(status.connected_ssid, "Home", sizeof("Home"));
    _Alignas(connectivity_manager_status_snapshot_t) uint8_t storage[sizeof(status) + 1U];
    uint8_t *unaligned = storage + 1U;
    memcpy(unaligned, &status, sizeof(status));
    _emit_payload(unaligned, sizeof(status));
    assert(observer.callbacks == 2U);
    assert(observer.scope == SETUP_WIFI_STATUS_GLOBAL);
    assert(observer.status.generation == 2U);
    assert(observer.status.ipv4_address == 0x0100007FU);
    assert(setup_wifi_adapter_close(&adapter) == ESP_OK);
}

static void _test_malformed_status_rejected(void)
{
    test_observer_t observer = {0};
    setup_wifi_adapter_t adapter;
    _open(&adapter, &observer);
    connectivity_manager_status_snapshot_t malformed = s_status;
    malformed.generation = 2U;
    malformed.state = CONNECTIVITY_MANAGER_STATE_IP_READY;
    memset(malformed.connected_ssid, 'A', sizeof(malformed.connected_ssid));
    _emit(&malformed);
    assert(observer.callbacks == 1U);
    assert(setup_wifi_adapter_close(&adapter) == ESP_OK);
}

int main(void)
{
    _reset();
    _test_saved_network_operations();
    _reset();
    _test_old_operation_terminal_is_filtered();
    _reset();
    _test_external_status_and_late_terminal();
    _reset();
    _test_unaligned_valid_payload();
    _reset();
    _test_malformed_status_rejected();
    puts("setup Wi-Fi adapter tests passed");
    return 0;
}
