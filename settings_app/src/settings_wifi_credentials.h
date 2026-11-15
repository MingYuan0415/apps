#ifndef __SETTINGS_WIFI_CREDENTIALS_H__
#define __SETTINGS_WIFI_CREDENTIALS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_WIFI_CREDENTIALS_SSID_MAX_BYTES 32U
#define SETTINGS_WIFI_CREDENTIALS_PASSWORD_MAX_BYTES 64U
#define SETTINGS_WIFI_CREDENTIALS_ARG_TYPE 0x5753U
#define SETTINGS_WIFI_CREDENTIALS_CONNECT_TIMEOUT_MS 30000U

/** @brief Typed Blob payload carrying one scan target into the credential page. */
typedef struct settings_wifi_credentials_target
{
    uint8_t security; /**< 0=open, 1=personal; values match connectivity_manager_security_t. */
    uint8_t ssid_length; /**< Valid SSID bytes, 0..32. */
    uint8_t reserved[2]; /**< Must be zero. */
    char ssid[SETTINGS_WIFI_CREDENTIALS_SSID_MAX_BYTES + 1U]; /**< Raw SSID bytes plus NUL. */
} settings_wifi_credentials_target_t;

_Static_assert(sizeof(settings_wifi_credentials_target_t) <=
               APP_MANAGER_TYPED_BLOB_PAYLOAD_BYTES,
               "Wi-Fi target exceeds Typed Blob payload");

/** @brief Minimal status view forwarded to the pure connection flow. */
typedef struct settings_wifi_credentials_status_view
{
    uint64_t operation_id; /**< Manager operation identifier. */
    bool operation_complete; /**< Terminal result is available. */
    bool last_error_ok; /**< True when the terminal result is ESP_OK. */
} settings_wifi_credentials_status_view_t;

/** @brief One foreground connection attempt. */
typedef struct settings_wifi_credentials_flow
{
    uint64_t operation_id; /**< Nonzero after begin. */
    uint32_t deadline_ms; /**< Monotonic deadline. */
    bool pending; /**< True while waiting for the terminal result. */
} settings_wifi_credentials_flow_t;

/** @brief Pure flow state after one poll. */
typedef enum settings_wifi_credentials_flow_result
{
    SETTINGS_WIFI_CREDENTIALS_FLOW_NONE = 0,
    SETTINGS_WIFI_CREDENTIALS_FLOW_WAIT,
    SETTINGS_WIFI_CREDENTIALS_FLOW_SUCCEEDED,
    SETTINGS_WIFI_CREDENTIALS_FLOW_FAILED,
    SETTINGS_WIFI_CREDENTIALS_FLOW_TIMEOUT,
} settings_wifi_credentials_flow_result_t;

/**
 * @brief Validate SSID/password for the local WPA input.
 *
 * Personal passphrases accept 8-63 printable ASCII characters or 64 hex
 * characters. This is intentionally stricter than the manager's raw-byte
 * importer, which must also accept credentials from external provisioning.
 */
bool settings_wifi_credentials_validate(const char *ssid, const char *password,
                                        bool personal);

/** @brief Copy a scan record's SSID and security into a target payload. */
bool settings_wifi_credentials_target_from_scan(
    const char *ssid, uint8_t security, settings_wifi_credentials_target_t *target);

/** @brief Decode and validate a credential-page Typed Blob. */
bool settings_wifi_credentials_target_decode(
    const app_manager_typed_blob_t *blob,
    settings_wifi_credentials_target_t *target);

/** @brief Start a flow for one admitted manager operation. */
void settings_wifi_credentials_flow_begin(settings_wifi_credentials_flow_t *flow,
        uint64_t operation_id, uint32_t now_ms);

/** @brief Clear a flow after terminal handling or page teardown. */
void settings_wifi_credentials_flow_clear(settings_wifi_credentials_flow_t *flow);

/** @brief Track a flow against one status view and the monotonic clock. */
settings_wifi_credentials_flow_result_t settings_wifi_credentials_flow_track(
    settings_wifi_credentials_flow_t *flow,
    const settings_wifi_credentials_status_view_t *status, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* __SETTINGS_WIFI_CREDENTIALS_H__ */
