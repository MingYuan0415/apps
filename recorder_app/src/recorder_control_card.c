#define DBG_TAG "recorder_control_card"
#include "mt_log.h"

#include "app_ui.h"
#include "recorder_app_internal.h"

#include <stdio.h>
#include <string.h>

static app_ui_activity_t s_recorder_card;
static bool s_recorder_card_mounted;
static bool s_recorder_card_last_active;

static void _recorder_card_open_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        app_ui_request_open_page(APP_MANAGER_ID_RECORDER, "root");
    }
}

static void _recorder_card_refresh(void *opaque)
{
    app_ui_activity_t *card = opaque;
    recorder_service_snapshot_t snapshot;
    if (recorder_service_get_snapshot(&snapshot) != ESP_OK)
    {
        app_ui_label_set_text_if(card->detail, "录音服务不可用");
        app_ui_label_set_text_if(card->value, "--");
        return;
    }
    char duration[16];
    recorder_ui_format_mmss(snapshot.duration_ms, duration, sizeof(duration));
    const bool paused = snapshot.state == RECORDER_SERVICE_PAUSED;
    app_ui_label_set_text_if(card->title, "语音备忘录");
    app_ui_label_set_text_if(card->detail, !snapshot.storage_ready ?
                             (app_ui_has_internal_storage() ? "内置存储未挂载" :
                              "存储卡未挂载") :
                             snapshot.operation_pending ? "正在处理" : paused ? "已暂停" : "录音中");
    app_ui_label_set_text_if(card->value, duration);
}

static esp_err_t _recorder_card_mount(lv_obj_t *parent, void **out_state)
{
    if (parent == NULL || out_state == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    *out_state = &s_recorder_card;
    const esp_err_t result = app_ui_activity_create(parent, &s_recorder_card, _recorder_card_open_event);
    if (result == ESP_OK)
    {
        s_recorder_card_mounted = true;
        _recorder_card_refresh(&s_recorder_card);
    }
    return result;
}

static void _recorder_card_unmount(void *opaque)
{
    (void)opaque;
    memset(&s_recorder_card, 0, sizeof(s_recorder_card));
    s_recorder_card_mounted = false;
    s_recorder_card_last_active = false;
}

static bool _recorder_card_is_active(void)
{
    recorder_service_snapshot_t snapshot;
    if (recorder_service_get_snapshot(&snapshot) != ESP_OK)
    {
        return s_recorder_card_mounted && s_recorder_card_last_active;
    }
    const bool active = snapshot.state == RECORDER_SERVICE_RECORDING ||
                        snapshot.state == RECORDER_SERVICE_PAUSED;
    s_recorder_card_last_active = active;
    return active;
}

const app_manager_control_center_card_ops_t recorder_control_center_card_ops =
{
    .is_active = _recorder_card_is_active,
    .mount = _recorder_card_mount,
    .refresh = _recorder_card_refresh,
    .unmount = _recorder_card_unmount,
};
