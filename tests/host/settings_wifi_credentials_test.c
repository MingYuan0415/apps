#include "settings_wifi_credentials.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_validation(void)
{
    char ssid32[33];
    char ssid33[34];
    char password63[64];
    char hex64[65];
    memset(ssid32, 'a', 32U);
    ssid32[32] = '\0';
    memset(ssid33, 'a', 33U);
    ssid33[33] = '\0';
    memset(password63, 'p', 63U);
    password63[63] = '\0';
    memset(hex64, 'a', 64U);
    hex64[64] = '\0';

    assert(!settings_wifi_credentials_validate(NULL, "", false));
    assert(!settings_wifi_credentials_validate("", "", false));
    assert(settings_wifi_credentials_validate("HomeNet", "", false));
    assert(!settings_wifi_credentials_validate("HomeNet", "x", false));
    assert(settings_wifi_credentials_validate(ssid32, "password1", true));
    assert(!settings_wifi_credentials_validate(ssid33, "password1", true));
    assert(!settings_wifi_credentials_validate("HomeNet", "1234567", true));
    assert(settings_wifi_credentials_validate("HomeNet", "12345678", true));
    assert(settings_wifi_credentials_validate("HomeNet", password63, true));
    assert(settings_wifi_credentials_validate("HomeNet", hex64, true));
    memset(hex64, 'z', 64U);
    assert(!settings_wifi_credentials_validate("HomeNet", hex64, true));
    assert(!settings_wifi_credentials_validate("HomeNet", "密码12345678", true));
    /* 11 Chinese characters are 33 UTF-8 bytes but only 11 code points. */
    assert(!settings_wifi_credentials_validate("中文路由器中文路由器中", "password1",
            true));
}

static void test_target_codec(void)
{
    settings_wifi_credentials_target_t target;
    assert(settings_wifi_credentials_target_from_scan("HomeNet",
            1U, &target));
    assert(target.ssid_length == 7U);
    assert(strcmp(target.ssid, "HomeNet") == 0);
    assert(!settings_wifi_credentials_target_from_scan("",
            0U, &target));
    assert(!settings_wifi_credentials_target_from_scan("HomeNet", 2U, &target));

    app_manager_typed_blob_t blob;
    memset(&blob, 0, sizeof(blob));
    blob.version = APP_MANAGER_TYPED_BLOB_VERSION;
    blob.type = SETTINGS_WIFI_CREDENTIALS_ARG_TYPE;
    blob.size = sizeof(target);
    memcpy(blob.payload, &target, sizeof(target));
    settings_wifi_credentials_target_t decoded;
    assert(settings_wifi_credentials_target_decode(&blob, &decoded));
    assert(decoded.security == 1U);
    assert(strcmp(decoded.ssid, "HomeNet") == 0);

    settings_wifi_credentials_target_t empty;
    memset(&empty, 0, sizeof(empty));
    empty.security = 0U;
    empty.ssid_length = 0U;
    memcpy(blob.payload, &empty, sizeof(empty));
    assert(!settings_wifi_credentials_target_decode(&blob, &decoded));

    blob.size = sizeof(target) - 1U;
    assert(!settings_wifi_credentials_target_decode(&blob, &decoded));
    blob.size = sizeof(target);
    blob.type = 0x1234U;
    assert(!settings_wifi_credentials_target_decode(&blob, &decoded));
}

static void test_flow(void)
{
    settings_wifi_credentials_flow_t flow;
    settings_wifi_credentials_status_view_t status =
    {
        .operation_id = 9U,
        .operation_complete = false,
        .last_error_ok = false,
    };
    settings_wifi_credentials_flow_begin(&flow, 9U, 100U);
    assert(flow.pending);
    assert(settings_wifi_credentials_flow_track(&flow, &status, 200U) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_WAIT);
    status.operation_id = 10U;
    status.operation_complete = true;
    status.last_error_ok = true;
    assert(settings_wifi_credentials_flow_track(&flow, &status, 300U) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_WAIT);
    status.operation_id = 9U;
    assert(settings_wifi_credentials_flow_track(&flow, &status, 300U) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_SUCCEEDED);
    assert(!flow.pending);

    settings_wifi_credentials_flow_begin(&flow, 11U, 100U);
    status.operation_id = 11U;
    status.operation_complete = true;
    status.last_error_ok = false;
    assert(settings_wifi_credentials_flow_track(&flow, &status, 200U) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_FAILED);

    settings_wifi_credentials_flow_begin(&flow, 12U, 100U);
    status.operation_id = 12U;
    status.operation_complete = false;
    assert(settings_wifi_credentials_flow_track(&flow, &status,
            100U + SETTINGS_WIFI_CREDENTIALS_CONNECT_TIMEOUT_MS) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_TIMEOUT);
    settings_wifi_credentials_flow_begin(&flow, 13U, 100U);
    assert(settings_wifi_credentials_flow_track(&flow, NULL,
            100U + SETTINGS_WIFI_CREDENTIALS_CONNECT_TIMEOUT_MS) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_TIMEOUT);
    settings_wifi_credentials_flow_clear(&flow);
    assert(settings_wifi_credentials_flow_track(&flow, &status, 0U) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_NONE);

    /* Operation ids are 64-bit in connectivity_manager; a 32-bit flow field
     * would compare a truncated id and never see the terminal result. */
    const uint64_t large_id = UINT64_C(0x100000001);
    settings_wifi_credentials_flow_begin(&flow, large_id, 100U);
    status.operation_id = large_id;
    status.operation_complete = true;
    status.last_error_ok = true;
    assert(settings_wifi_credentials_flow_track(&flow, &status, 200U) ==
           SETTINGS_WIFI_CREDENTIALS_FLOW_SUCCEEDED);
}

int main(void)
{
    test_validation();
    test_target_codec();
    test_flow();
    puts("Wi-Fi credentials validation and flow tests passed");
    return 0;
}
