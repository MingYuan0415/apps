#ifndef __SETUP_WIFI_ADAPTER_H__
#define __SETUP_WIFI_ADAPTER_H__

#include <stdbool.h>
#include <stdint.h>

#include "connectivity_manager.h"
#include "event_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Scope of one delivered connectivity snapshot. */
typedef enum
{
    SETUP_WIFI_STATUS_GLOBAL = 0, /**< Global connectivity update. */
    SETUP_WIFI_STATUS_OPERATION, /**< Exact owned-operation update. */
} setup_wifi_status_scope_t;

/**
 * @brief Receive one validated connectivity snapshot on the LVGL worker.
 *
 * @note The snapshot pointer is valid only during the callback.
 *
 * @param snapshot is the immutable manager snapshot.
 * @param scope identifies a global or exact-operation update.
 * @param user_data is the adapter callback context.
 */
typedef void (*setup_wifi_status_cb_t)(
    const connectivity_manager_status_snapshot_t *snapshot,
    setup_wifi_status_scope_t scope,
    void *user_data);

/**
 * @brief Page-private subscription and saved-network operation state.
 *
 * @note A zeroed context owns no resources. Every API is LVGL-worker-only.
 */
typedef struct setup_wifi_adapter
{
    connectivity_manager_operation_id_t operation_id; /**< Active operation. */
    event_bus_sub_handle_t status_subscription; /**< Manager subscription. */
    uint64_t last_status_generation; /**< Last accepted generation. */
    setup_wifi_status_cb_t status; /**< Foreground status consumer. */
    void *user_data; /**< Opaque callback context. */
} setup_wifi_adapter_t;

/**
 * @brief Subscribe to connectivity snapshots.
 *
 * @param adapter is a zeroed page-private adapter context.
 * @param status receives validated snapshots on the LVGL worker.
 * @param user_data is retained as callback context.
 * @return ESP_OK when ready, otherwise an ESP-IDF error after rollback.
 */
esp_err_t setup_wifi_adapter_open(
    setup_wifi_adapter_t *adapter,
    setup_wifi_status_cb_t status,
    void *user_data);

/**
 * @brief Retry the named saved network without switching to a fallback.
 * @param adapter owns the open manager subscription.
 * @param ssid Requested network, copied on admission.
 * @return ESP_OK when admitted, otherwise an ESP-IDF error.
 */
esp_err_t setup_wifi_adapter_reconnect_saved(setup_wifi_adapter_t *adapter, const char *ssid);

/**
 * @brief Cancel the exact operation owned by the adapter.
 * @param adapter owns the operation to cancel.
 * @return ESP_OK when cancellation is marked; ESP_ERR_NOT_FOUND when already
 *         terminal; otherwise an ESP-IDF error.
 */
esp_err_t setup_wifi_adapter_cancel(setup_wifi_adapter_t *adapter);

/**
 * @brief Release the manager subscription and tracked operation.
 *
 * @note Closing never disconnects an established global link. Unresolved
 *       operation ownership remains in the context so a later close can retry.
 *
 * @param adapter owns the resources to release.
 * @return First non-terminal cleanup error, or ESP_OK.
 */
esp_err_t setup_wifi_adapter_close(setup_wifi_adapter_t *adapter);

/**
 * @brief Report whether the adapter owns its manager subscription.
 * @param adapter is the page-private adapter context.
 * @return true when open; false otherwise.
 */
bool setup_wifi_adapter_is_open(const setup_wifi_adapter_t *adapter);

/**
 * @brief Report whether the adapter owns an exact in-flight operation.
 * @param adapter is the page-private adapter context.
 * @return true when an operation is owned; false otherwise.
 */
bool setup_wifi_adapter_has_operation(const setup_wifi_adapter_t *adapter);

#ifdef __cplusplus
}
#endif

#endif /* __SETUP_WIFI_ADAPTER_H__ */
