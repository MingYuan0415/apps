#ifndef __APP_WIFI_CREDENTIALS_H__
#define __APP_WIFI_CREDENTIALS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_WIFI_CREDENTIALS_SSID_MAX_BYTES 32U
#define APP_WIFI_CREDENTIALS_PASSWORD_MAX_BYTES 64U
#define APP_WIFI_CREDENTIALS_ARG_TYPE 0x5753U
#define APP_WIFI_CREDENTIALS_CONNECT_TIMEOUT_MS 30000U
#define APP_WIFI_CREDENTIALS_PAGE_ID "wifi-credentials"

/** Network list from Settings, reusable with the credentials route in the caller stack. */
extern const app_manager_page_definition_t settings_wifi_page_definition;
extern const app_manager_page_definition_t app_wifi_credentials_page_definition;

/**
 * @brief Open the credential page with an optional scanned target.
 * @param app_id App owning the route.
 * @param ssid Selected network, or NULL for manual entry.
 * @param security Security class from the scan.
 * @return Admission status, or ESP_ERR_NOT_SUPPORTED for an unusable target.
 */
esp_err_t app_wifi_credentials_open(const char *app_id, const char *ssid, uint8_t security);

/** @brief Typed Blob payload carrying one scan target into the credential page. */
typedef struct app_wifi_credentials_target
{
    uint8_t security; /**< 0=open, 1=personal; values match connectivity_manager_security_t. */
    uint8_t ssid_length; /**< Valid SSID bytes, 0..32. */
    uint8_t reserved[2]; /**< Must be zero. */
    char ssid[APP_WIFI_CREDENTIALS_SSID_MAX_BYTES + 1U]; /**< Raw SSID bytes plus NUL. */
} app_wifi_credentials_target_t;

_Static_assert(sizeof(app_wifi_credentials_target_t) <=
               APP_MANAGER_TYPED_BLOB_PAYLOAD_BYTES,
               "Wi-Fi target exceeds Typed Blob payload");

/** @brief Minimal status view forwarded to the pure connection flow. */
typedef struct app_wifi_credentials_status_view
{
    uint64_t operation_id; /**< Manager operation identifier. */
    bool operation_complete; /**< Terminal result is available. */
    bool last_error_ok; /**< True when the terminal result is ESP_OK. */
} app_wifi_credentials_status_view_t;

/** @brief One foreground connection attempt. */
typedef struct app_wifi_credentials_flow
{
    uint64_t operation_id; /**< Nonzero after begin. */
    uint32_t deadline_ms; /**< Monotonic deadline. */
    bool pending; /**< True while waiting for the terminal result. */
} app_wifi_credentials_flow_t;

/** @brief Pure flow state after one poll. */
typedef enum app_wifi_credentials_flow_result
{
    APP_WIFI_CREDENTIALS_FLOW_NONE = 0,
    APP_WIFI_CREDENTIALS_FLOW_WAIT,
    APP_WIFI_CREDENTIALS_FLOW_SUCCEEDED,
    APP_WIFI_CREDENTIALS_FLOW_FAILED,
    APP_WIFI_CREDENTIALS_FLOW_TIMEOUT,
} app_wifi_credentials_flow_result_t;

/**
 * @brief Validate SSID/password for the local WPA input.
 *
 * Personal passphrases accept 8-63 printable ASCII characters or 64 hex
 * characters. This is intentionally stricter than the manager's raw-byte
 * importer, which must also accept credentials from external provisioning.
 */
bool app_wifi_credentials_validate(const char *ssid, const char *password,
                                   bool personal);

/** @brief Copy a scan record's SSID and security into a target payload. */
bool app_wifi_credentials_target_from_scan(
    const char *ssid, uint8_t security, app_wifi_credentials_target_t *target);

/** @brief Decode and validate a credential-page Typed Blob. */
bool app_wifi_credentials_target_decode(
    const app_manager_typed_blob_t *blob,
    app_wifi_credentials_target_t *target);

/** @brief Start a flow for one admitted manager operation. */
void app_wifi_credentials_flow_begin(app_wifi_credentials_flow_t *flow,
                                     uint64_t operation_id, uint32_t now_ms);

/** @brief Clear a flow after terminal handling or page teardown. */
void app_wifi_credentials_flow_clear(app_wifi_credentials_flow_t *flow);

/** @brief Track a flow against one status view and the monotonic clock. */
app_wifi_credentials_flow_result_t app_wifi_credentials_flow_track(
    app_wifi_credentials_flow_t *flow,
    const app_wifi_credentials_status_view_t *status, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* __APP_WIFI_CREDENTIALS_H__ */
