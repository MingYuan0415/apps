#include "settings_wifi_credentials.h"

#include <ctype.h>
#include <string.h>

static bool _credentials_ssid_valid(const char *ssid)
{
    if (ssid == NULL)
    {
        return false;
    }
    const size_t length = strlen(ssid);
    return length > 0U &&
           length <= SETTINGS_WIFI_CREDENTIALS_SSID_MAX_BYTES;
}

static bool _credentials_printable_ascii(const char *text, size_t length)
{
    if (text == NULL)
    {
        return false;
    }
    /* Wi-Fi WPA/WPA2 passphrases are 8-63 printable ASCII characters. The
     * manager accepts opaque bytes for imported profiles, but the local input
     * surface deliberately rejects non-ASCII text before it can reach the
     * radio as an invalid passphrase. */
    for (size_t index = 0U; index < length; ++index)
    {
        const unsigned char value = (unsigned char)text[index];
        if (value < 0x20U || value > 0x7EU)
        {
            return false;
        }
    }
    return true;
}

static bool _credentials_hex(const char *text, size_t length)
{
    if (text == NULL || length != 64U)
    {
        return false;
    }
    for (size_t index = 0U; index < length; ++index)
    {
        if (isxdigit((unsigned char)text[index]) == 0)
        {
            return false;
        }
    }
    return true;
}

bool settings_wifi_credentials_validate(const char *ssid, const char *password,
                                        bool personal)
{
    if (!_credentials_ssid_valid(ssid) || password == NULL)
    {
        return false;
    }
    if (!personal)
    {
        return password[0] == '\0';
    }
    const size_t length = strlen(password);
    if (length >= 8U && length <= 63U)
    {
        return _credentials_printable_ascii(password, length);
    }
    return _credentials_hex(password, length);
}

bool settings_wifi_credentials_target_from_scan(
    const char *ssid, uint8_t security, settings_wifi_credentials_target_t *target)
{
    if (target == NULL || security > 1U || !_credentials_ssid_valid(ssid))
    {
        return false;
    }
    memset(target, 0, sizeof(*target));
    const size_t length = strlen(ssid);
    target->security = security;
    target->ssid_length = (uint8_t)length;
    memcpy(target->ssid, ssid, length);
    target->ssid[length] = '\0';
    return true;
}

bool settings_wifi_credentials_target_decode(
    const app_manager_typed_blob_t *blob,
    settings_wifi_credentials_target_t *target)
{
    if (blob == NULL || target == NULL ||
            blob->version != APP_MANAGER_TYPED_BLOB_VERSION ||
            blob->type != SETTINGS_WIFI_CREDENTIALS_ARG_TYPE ||
            blob->size != sizeof(*target))
    {
        return false;
    }
    settings_wifi_credentials_target_t decoded;
    memcpy(&decoded, blob->payload, sizeof(decoded));
    if (decoded.security > 1U || decoded.ssid_length == 0U ||
            decoded.ssid_length > SETTINGS_WIFI_CREDENTIALS_SSID_MAX_BYTES ||
            decoded.reserved[0] != 0U || decoded.reserved[1] != 0U ||
            memchr(decoded.ssid, '\0', decoded.ssid_length) != NULL)
    {
        return false;
    }
    decoded.ssid[decoded.ssid_length] = '\0';
    *target = decoded;
    return true;
}

void settings_wifi_credentials_flow_begin(settings_wifi_credentials_flow_t *flow,
        uint64_t operation_id, uint32_t now_ms)
{
    if (flow == NULL)
    {
        return;
    }
    flow->operation_id = operation_id;
    flow->deadline_ms = now_ms + SETTINGS_WIFI_CREDENTIALS_CONNECT_TIMEOUT_MS;
    flow->pending = operation_id != 0U;
}

void settings_wifi_credentials_flow_clear(settings_wifi_credentials_flow_t *flow)
{
    if (flow != NULL)
    {
        memset(flow, 0, sizeof(*flow));
    }
}

settings_wifi_credentials_flow_result_t settings_wifi_credentials_flow_track(
    settings_wifi_credentials_flow_t *flow,
    const settings_wifi_credentials_status_view_t *status, uint32_t now_ms)
{
    if (flow == NULL || !flow->pending)
    {
        return SETTINGS_WIFI_CREDENTIALS_FLOW_NONE;
    }
    if (status != NULL && status->operation_complete &&
            status->operation_id == flow->operation_id)
    {
        flow->pending = false;
        return status->last_error_ok ?
               SETTINGS_WIFI_CREDENTIALS_FLOW_SUCCEEDED :
               SETTINGS_WIFI_CREDENTIALS_FLOW_FAILED;
    }
    if ((int32_t)(now_ms - flow->deadline_ms) >= 0)
    {
        flow->pending = false;
        return SETTINGS_WIFI_CREDENTIALS_FLOW_TIMEOUT;
    }
    return SETTINGS_WIFI_CREDENTIALS_FLOW_WAIT;
}
