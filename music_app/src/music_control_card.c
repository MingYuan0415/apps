#define DBG_TAG "music_control_card"
#include "mt_log.h"

#include "music_app_internal.h"

#include <stdio.h>
#include <string.h>

static app_ui_activity_t s_music_card;
static bool s_music_card_mounted;
static bool s_music_card_last_active;

static void _music_card_open_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        const esp_err_t result = music_ui_open_player();
        if (result != ESP_OK)
        {
            LOG_W("open player rejected: %s", esp_err_to_name(result));
        }
    }
}

static void _music_card_refresh(void *opaque)
{
    app_ui_activity_t *card = opaque;
    music_player_status_t status;
    if (music_service_get_player_status(&status) != ESP_OK)
    {
        app_ui_label_set_text_if(card->detail, "音乐服务不可用");
        app_ui_label_set_text_if(card->value, "--");
        return;
    }
    char elapsed[16];
    char detail[MUSIC_SERVICE_ARTIST_BYTES + 48];
    music_ui_format_time(status.position_ms, elapsed, sizeof(elapsed));
    (void)snprintf(detail, sizeof(detail), "%s · %s", music_ui_playback_text(status.state),
                   status.artist[0] != '\0' ? status.artist : "QQ 音乐");
    app_ui_label_set_text_if(card->title, status.title[0] != '\0' ? status.title : "QQ 音乐");
    app_ui_label_set_text_if(card->detail, detail);
    app_ui_label_set_text_if(card->value, elapsed);
}

static esp_err_t _music_card_mount(lv_obj_t *parent, void **out_state)
{
    if (parent == NULL || out_state == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    *out_state = &s_music_card;
    const esp_err_t result = app_ui_activity_create(parent, &s_music_card, _music_card_open_event);
    if (result == ESP_OK)
    {
        s_music_card_mounted = true;
        _music_card_refresh(&s_music_card);
    }
    return result;
}

static void _music_card_unmount(void *opaque)
{
    (void)opaque;
    memset(&s_music_card, 0, sizeof(s_music_card));
    s_music_card_mounted = false;
    s_music_card_last_active = false;
}

static bool _music_card_is_active(void)
{
    music_player_status_t status;
    if (music_service_get_player_status(&status) != ESP_OK)
    {
        /* A mounted card must survive a transient snapshot failure so its
         * refresh() can render the unavailable state. A cold failure stays
         * inactive and therefore never mounts a card. */
        return s_music_card_mounted && s_music_card_last_active;
    }
    const bool active = status.title[0] != '\0' &&
                        (status.state == MUSIC_PLAYBACK_BUFFERING ||
                         status.state == MUSIC_PLAYBACK_PLAYING ||
                         status.state == MUSIC_PLAYBACK_PAUSED ||
                         status.state == MUSIC_PLAYBACK_ERROR);
    s_music_card_last_active = active;
    return active;
}

const app_manager_control_center_card_ops_t music_control_center_card_ops =
{
    .is_active = _music_card_is_active,
    .mount = _music_card_mount,
    .refresh = _music_card_refresh,
    .unmount = _music_card_unmount,
};
