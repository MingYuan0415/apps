#include "apps_device_link_window.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static device_link_service_status_t s_status;
static esp_err_t s_get_result;
static esp_err_t s_set_result;
static esp_err_t s_open_result;
static esp_err_t s_close_result;
static unsigned s_set_calls;
static unsigned s_open_calls;
static unsigned s_close_calls;

esp_err_t device_link_service_get_status(device_link_service_status_t *status)
{
    assert(status != NULL);
    *status = s_status;
    return s_get_result;
}

esp_err_t device_link_service_set_enabled(bool enabled, uint32_t timeout_ms)
{
    assert(timeout_ms == 0U);
    s_set_calls++;
    if (s_set_result == ESP_OK)
    {
        s_status.desired_enabled = enabled;
        s_status.enabled = enabled;
    }
    return s_set_result;
}

esp_err_t device_link_service_open_window(void)
{
    s_open_calls++;
    if (s_open_result == ESP_OK)
    {
        s_status.active = true;
        s_status.window_remaining_ms = DEVICE_LINK_SERVICE_WINDOW_MS;
    }
    return s_open_result;
}

esp_err_t device_link_service_close_window(void)
{
    s_close_calls++;
    if (s_close_result == ESP_OK)
    {
        s_status.active = false;
        s_status.window_remaining_ms = 0U;
    }
    return s_close_result;
}

static void _test_reset(void)
{
    memset(&s_status, 0, sizeof(s_status));
    s_get_result = ESP_OK;
    s_set_result = ESP_OK;
    s_open_result = ESP_OK;
    s_close_result = ESP_OK;
    s_set_calls = 0U;
    s_open_calls = 0U;
    s_close_calls = 0U;
}

static void _test_ready_status(void)
{
    _test_reset();
    s_status.available = true;
    s_status.enabled = true;
    s_status.desired_enabled = true;
    s_status.policy_error = ESP_OK;
    s_status.generation = 1U;
}

static void _test_successful_flow_and_reentry(void)
{
    _test_ready_status();
    apps_pair_window_t window = {0};

    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_ENABLING);
    assert(s_set_calls == 0U && s_open_calls == 0U);

    /* Repeating begin while enabling/opening/open must not re-admit. */
    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_ENABLING);
    assert(s_set_calls == 0U);

    device_link_service_status_t snapshot = s_status;
    snapshot.transitioning = true;
    const char *progress = apps_pair_window_observe(&window, &snapshot);
    assert(progress != NULL && strcmp(progress, "正在开启蓝牙") == 0);
    assert(window.phase == APPS_PAIR_ENABLING);

    snapshot = s_status;
    snapshot.generation = 2U;
    progress = apps_pair_window_observe(&window, &snapshot);
    assert(progress != NULL && strcmp(progress, "正在开启配对窗口") == 0);
    assert(window.phase == APPS_PAIR_OPENING);
    assert(window.close_required);
    assert(window.requested_at == 2U);
    assert(s_open_calls == 1U);

    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_OPENING);
    assert(s_open_calls == 1U);

    snapshot = s_status;
    snapshot.generation = 2U;
    snapshot.active = true;
    snapshot.window_remaining_ms = DEVICE_LINK_SERVICE_WINDOW_MS;
    progress = apps_pair_window_observe(&window, &snapshot);
    assert(progress == NULL);
    assert(window.phase == APPS_PAIR_OPEN);

    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_OPEN);
    assert(s_open_calls == 1U);

    snapshot.active = false;
    snapshot.window_remaining_ms = 0U;
    progress = apps_pair_window_observe(&window, &snapshot);
    assert(progress == NULL);
    assert(window.phase == APPS_PAIR_IDLE);
    assert(!window.close_required);
}

static void _test_enable_and_open_failures(void)
{
    _test_reset();
    s_status.available = true;
    s_status.enabled = false;
    s_status.desired_enabled = false;
    apps_pair_window_t window = {0};

    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_ENABLING);
    assert(s_set_calls == 1U);
    assert(s_status.enabled && s_status.desired_enabled);

    /* A repeated begin in ENABLING must not resend set_enabled. */
    apps_pair_window_begin(&window);
    assert(s_set_calls == 1U);

    s_open_result = ESP_FAIL;
    device_link_service_status_t snapshot = s_status;
    snapshot.generation = 7U;
    const char *progress = apps_pair_window_observe(&window, &snapshot);
    assert(progress != NULL);
    assert(strcmp(progress, "无法开启配对窗口") == 0);
    assert(window.phase == APPS_PAIR_FAILED);
    assert(s_open_calls == 1U);
    assert(!window.close_required);

    _test_reset();
    s_status.available = true;
    s_status.enabled = false;
    s_status.desired_enabled = false;
    s_set_result = ESP_FAIL;
    window = (apps_pair_window_t)
    {
        0
    };
    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_FAILED);
    assert(s_set_calls == 1U);

    _test_reset();
    s_status.available = true;
    s_status.bound = true;
    window = (apps_pair_window_t)
    {
        0
    };
    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_FAILED);
    assert(s_set_calls == 0U);

    _test_reset();
    s_status.available = true;
    s_status.active = true;
    window = (apps_pair_window_t)
    {
        0
    };
    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_FAILED);

    _test_reset();
    s_get_result = ESP_FAIL;
    window = (apps_pair_window_t)
    {
        0
    };
    apps_pair_window_begin(&window);
    assert(window.phase == APPS_PAIR_FAILED);
}

static void _test_close_retry_and_null_guards(void)
{
    _test_ready_status();
    apps_pair_window_t window = {0};
    /* Open never completes before the user cancels. */
    window.requested_at = s_status.generation;

    apps_pair_window_begin(&window);
    device_link_service_status_t snapshot = s_status;
    snapshot.generation = 3U;
    s_open_result = ESP_OK;
    (void)apps_pair_window_observe(&window, &snapshot);
    assert(window.close_required);

    s_close_result = ESP_FAIL;
    assert(apps_pair_window_cancel(&window) == ESP_FAIL);
    assert(window.phase == APPS_PAIR_OPENING);
    assert(window.close_required);
    assert(s_close_calls == 1U);

    s_close_result = ESP_OK;
    assert(apps_pair_window_cancel(&window) == ESP_OK);
    assert(window.phase == APPS_PAIR_IDLE);
    assert(!window.close_required);
    assert(s_close_calls == 2U);

    assert(apps_pair_window_cancel(&window) == ESP_OK);
    assert(s_close_calls == 2U);

    assert(apps_pair_window_observe(NULL, &s_status) == NULL);
    assert(apps_pair_window_observe(&window, NULL) == NULL);
    assert(apps_pair_window_cancel(NULL) == ESP_OK);
    apps_pair_window_begin(NULL);
}

int main(void)
{
    assert(APPS_DEVICE_LINK_WINDOW_TOTAL_MS == 120000U);
    _test_successful_flow_and_reentry();
    _test_enable_and_open_failures();
    _test_close_retry_and_null_guards();
    return 0;
}
