#ifndef APPS_DEVICE_LINK_WINDOW_H
#define APPS_DEVICE_LINK_WINDOW_H

#include "device_link_service.h"

/**
 * @brief Total duration in milliseconds of a Device Link pairing window, shared
 *        by the settings Bluetooth page and the setup wizard countdown rings.
 *
 * Aliases the binding-window duration owned by the service header.
 */
#define APPS_DEVICE_LINK_WINDOW_TOTAL_MS DEVICE_LINK_SERVICE_WINDOW_MS

typedef enum
{
    APPS_PAIR_IDLE,
    APPS_PAIR_ENABLING,
    APPS_PAIR_OPENING,
    APPS_PAIR_OPEN,
    APPS_PAIR_FAILED,
} apps_pair_phase_t;

typedef struct
{
    apps_pair_phase_t phase;
    uint64_t requested_at;
    bool close_required;
} apps_pair_window_t;

/** @brief Start only from the explicit pairing action of a foreground page. */
static inline void apps_pair_window_begin(apps_pair_window_t *window)
{
    if (window == NULL)
    {
        return;
    }
    /* Repeating the action while a window is already being enabled, opened,
     * or observed must not submit another open request or drop the pending
     * close obligation. */
    if (window->phase == APPS_PAIR_ENABLING ||
            window->phase == APPS_PAIR_OPENING ||
            window->phase == APPS_PAIR_OPEN)
    {
        return;
    }
    device_link_service_status_t status;
    window->requested_at = 0U;
    if (device_link_service_get_status(&status) != ESP_OK || !status.available ||
            status.bound || status.active || status.revoke_pending)
    {
        window->phase = APPS_PAIR_FAILED;
        return;
    }
    window->phase = APPS_PAIR_ENABLING;
    if ((!status.enabled || !status.desired_enabled || status.policy_error != ESP_OK) &&
            device_link_service_set_enabled(true, 0U) != ESP_OK)
    {
        window->phase = APPS_PAIR_FAILED;
    }
}

/** @brief Advance on the latest service snapshot. Queue admission is asynchronous. */
static inline const char *apps_pair_window_observe(apps_pair_window_t *window,
        const device_link_service_status_t *status)
{
    if (window == NULL || status == NULL)
    {
        return NULL;
    }
    if (window->phase == APPS_PAIR_ENABLING)
    {
        if (status->transitioning)
        {
            return "正在开启蓝牙";
        }
        if (!status->available || !status->enabled || !status->desired_enabled ||
                status->policy_error != ESP_OK || status->bound || status->binding_unknown ||
                status->revoke_pending ||
                device_link_service_open_window() != ESP_OK)
        {
            window->phase = APPS_PAIR_FAILED;
        }
        else
        {
            window->requested_at = status->generation;
            window->close_required = true;
            window->phase = APPS_PAIR_OPENING;
        }
    }
    if (window->phase == APPS_PAIR_OPENING)
    {
        if (status->active && status->window_remaining_ms > 0U)
        {
            window->phase = APPS_PAIR_OPEN;
        }
        else if (status->generation > window->requested_at &&
                 (status->last_error != ESP_OK || !status->enabled || status->bound))
        {
            window->phase = APPS_PAIR_FAILED;
        }
        else
        {
            return "正在开启配对窗口";
        }
    }
    if (window->phase == APPS_PAIR_OPEN && !status->active)
    {
        window->phase = APPS_PAIR_IDLE;
        window->close_required = false;
    }
    if (window->phase == APPS_PAIR_FAILED)
    {
        return status->bound ? "已绑定手机" :
               (status->enabled ? "无法开启配对窗口" : "蓝牙开启失败");
    }
    return NULL;
}

/** @brief Cancel the foreground intent and close any submitted window. */
static inline esp_err_t apps_pair_window_cancel(apps_pair_window_t *window)
{
    if (window == NULL)
    {
        return ESP_OK;
    }
    if (window->close_required)
    {
        const esp_err_t result = device_link_service_close_window();
        if (result != ESP_OK && result != ESP_ERR_INVALID_STATE)
        {
            return result;
        }
        window->close_required = false;
    }
    window->phase = APPS_PAIR_IDLE;
    return ESP_OK;
}

#endif /* APPS_DEVICE_LINK_WINDOW_H */
