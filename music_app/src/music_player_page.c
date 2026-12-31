#include "music_app_internal.h"

#include "audio_service.h"
#include "event_bus.h"
#include "music_lyrics_view.h"

#include <stdio.h>
#include <string.h>

#define MUSIC_PLAYER_COVER_TIMEOUT_MS 12000U
#define MUSIC_PLAYER_COVER_MAX_ATTEMPTS 2U
#define MUSIC_PLAYER_NOTICE_MS 2500U
#define MUSIC_PLAYER_PROGRESS_MAX 1000U

typedef struct music_player_state
{
    lv_obj_t *root;
    lv_obj_t *context_label;
    lv_obj_t *meta_label;
    lv_obj_t *browse;
    lv_obj_t *browse_title;
    lv_obj_t *daily;
    lv_obj_t *daily_title;
    lv_obj_t *liked;
    lv_obj_t *browse_action;
    lv_obj_t *retry_button;
    lv_obj_t *browse_volume;
    lv_obj_t *player_volume;
    lv_obj_t *play_view;
    lv_obj_t *title_label;
    lv_obj_t *artist_label;
    lv_obj_t *lyric_previous;
    lv_obj_t *lyric_current;
    lv_obj_t *lyric_next;
    lv_obj_t *progress_bar;
    lv_obj_t *position_label;
    lv_obj_t *duration_label;
    lv_obj_t *previous_button;
    lv_obj_t *play_button;
    lv_obj_t *next_button;
    lv_obj_t *queue_button;
    lv_obj_t *menu_button;
    lv_obj_t *mode_icon;
    lv_obj_t *mode_label;
    lv_obj_t *sheet;
    lv_timer_t *timer;
    event_bus_sub_handle_t subscription;
    music_lyrics_view_t lyrics;
    music_ui_cover_t cover;
    uint32_t cover_token;
    uint32_t cover_requested_ms;
    uint8_t cover_attempts;
    bool cover_pending;
    const char *notice;
    uint32_t notice_ms;
    uint32_t routed_login_ms;
    int32_t shown_progress;
    uint32_t shown_icon;
    uint8_t shown_mode;
    app_ui_status_t meta_kind;
    bool service_retry;
    bool requested_home;
    bool routed_login;
    bool scroll_active;
    bool muted;
} music_player_state_t;

_Static_assert(sizeof(music_player_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Music player state exceeds the page arena");

static lv_obj_t *_player_box(lv_obj_t *parent, lv_flex_flow_t flow, int32_t height)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_PCT(100), height);
    lv_obj_set_flex_flow(box, flow);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(box, false);
    return box;
}

static lv_obj_t *_player_button(lv_obj_t *parent, lv_flex_flow_t flow,
                                lv_event_cb_t callback, music_player_state_t *state)
{
    lv_obj_t *button = app_ui_button_target_create(parent, LV_PCT(100), LV_SIZE_CONTENT, callback, state);
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(MUSIC_COLOR_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_flex_flow(button, flow);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return button;
}

static lv_obj_t *_player_scroll_summary(lv_obj_t *parent,
                                        app_theme_font_id_t font,
                                        uint32_t color, lv_text_align_t align)
{
    lv_obj_t *label = music_ui_scroll_label(parent, "", font, color,
                                            LV_PCT(100));
    lv_obj_set_style_text_align(label, align, 0);
    return label;
}

static void _player_set_scroll_active(music_player_state_t *state, bool active)
{
    if (state->scroll_active == active)
    {
        return;
    }
    state->scroll_active = active;
    music_ui_scroll_label_set_active(state->title_label, active);
    music_ui_scroll_label_set_active(state->artist_label, active);
}

static lv_obj_t *_player_lyric_summary(lv_obj_t *parent,
                                       app_theme_font_id_t font,
                                       uint32_t color, lv_text_align_t align)
{
    lv_obj_t *label = music_ui_line_label(parent, "", font, color, LV_PCT(100));
    lv_obj_set_style_text_align(label, align, 0);
    return label;
}

static void _player_set_progress(music_player_state_t *state, const music_player_status_t *status)
{
    char time[16];
    music_ui_format_time(status->position_ms, time, sizeof(time));
    app_ui_label_set_text_if(state->position_label, time);
    int32_t progress = 0;
    if (status->duration_ms != 0U)
    {
        music_ui_format_time(status->duration_ms, time, sizeof(time));
        progress = status->position_ms >= status->duration_ms ? MUSIC_PLAYER_PROGRESS_MAX :
                   (uint64_t)status->position_ms * MUSIC_PLAYER_PROGRESS_MAX / status->duration_ms;
    }
    app_ui_label_set_text_if(state->duration_label, status->duration_ms == 0U ? "--:--" : time);
    if (progress != state->shown_progress)
    {
        lv_bar_set_value(state->progress_bar, progress, LV_ANIM_OFF);
        state->shown_progress = progress;
    }
}

static void _player_update_lyrics(music_player_state_t *state, const music_player_status_t *status)
{
    const char *previous = NULL;
    const char *current = NULL;
    const char *next = NULL;
    (void)music_lyrics_view_poll(&state->lyrics, status, lv_tick_get());
    if (!music_ui_lyric_triplet(state->lyrics.snapshot, status->position_ms,
                                &previous, &current, &next))
    {
        current = state->lyrics.failed ? "歌词加载失败" :
                  state->lyrics.loading ? "歌词加载中…" : "暂无歌词";
    }
    app_ui_label_set_text_if(state->lyric_previous, previous != NULL ? previous : "");
    app_ui_label_set_text_if(state->lyric_current, current[0] != '\0' ? current : "·");
    app_ui_label_set_text_if(state->lyric_next, next != NULL ? next : "");
}

static void _player_reset_cover(music_player_state_t *state)
{
    music_ui_cover_release(&state->cover);
    state->cover_token = 0U;
    state->cover_attempts = 0U;
    state->cover_pending = false;
}

static void _player_update_cover(music_player_state_t *state, const char *url)
{
    const uint32_t token = url[0] != '\0' ? music_ui_url_token(url) : 0U;
    if (token != state->cover_token)
    {
        _player_reset_cover(state);
        state->cover_token = token;
    }
    if (token == 0U || state->cover.image != NULL ||
            state->cover_attempts >= MUSIC_PLAYER_COVER_MAX_ATTEMPTS ||
            (state->cover_pending && lv_tick_get() - state->cover_requested_ms <
             MUSIC_PLAYER_COVER_TIMEOUT_MS))
    {
        return;
    }
    const music_image_t *image = NULL;
    ++state->cover_attempts;
    state->cover_requested_ms = lv_tick_get();
    const esp_err_t result = music_service_image_acquire(url, state->cover.size,
        state->cover.size, token, &image);
    state->cover_pending = result == ESP_ERR_NOT_FOUND;
    if (result == ESP_OK && image != NULL)
    {
        music_ui_cover_set_image(&state->cover, (music_image_t *)image);
    }
}

static void _player_notice(music_player_state_t *state, const char *message)
{
    state->notice = message;
    state->notice_ms = lv_tick_get();
}

static void _player_meta(music_player_state_t *state, const char *text, app_ui_status_t kind)
{
    if (lv_tick_get() - state->notice_ms >= MUSIC_PLAYER_NOTICE_MS)
    {
        state->notice = NULL;
    }
    if (state->notice != NULL)
    {
        text = state->notice;
        kind = APP_UI_STATUS_WARNING;
    }
    if (kind != state->meta_kind)
    {
        state->meta_kind = kind;
        app_ui_set_status_text(state->meta_label, text, kind);
    }
    else
    {
        app_ui_label_set_text_if(state->meta_label, text);
    }
}

static const music_playlist_t *_player_shortcut(const music_home_snapshot_t *home, bool daily)
{
    if (!daily)
    {
        return music_ui_liked_playlist(home);
    }
    return home != NULL && home->recommended_count > 0U ? &home->recommended[0] : NULL;
}

static void _player_dismiss(music_player_state_t *state)
{
    if (state->sheet != NULL)
    {
        app_ui_sheet_dismiss(state->sheet);
        state->sheet = NULL;
    }
}

static void _player_browse_update(music_player_state_t *state, const music_player_status_t *status)
{
    _player_dismiss(state);
    const bool unavailable = status == NULL;
    const bool failed = !unavailable && status->state == MUSIC_PLAYBACK_ERROR;
    state->service_retry = unavailable;
    _player_set_scroll_active(state, false);
    lv_obj_set_hidden(state->browse, false);
    lv_obj_set_hidden(state->queue_button, false);
    lv_obj_set_hidden(state->menu_button, true);
    lv_obj_set_hidden(state->play_view, true);
    if (state->cover_token != 0U)
    {
        _player_reset_cover(state);
    }
    if (state->lyrics.songmid[0] != '\0')
    {
        music_lyrics_view_reset(&state->lyrics);
    }
    if (state->shown_icon != 0U)
    {
        music_ui_set_button_busy(state->play_button, false);
        state->shown_icon = 0U;
    }
    app_ui_label_set_text_if(state->context_label, "QQ 音乐");
    app_ui_label_set_text_if(state->browse_title, unavailable ? "音乐服务不可用" :
                             failed ? "播放失败" : "听点什么？");
    lv_obj_set_hidden(state->browse_action, unavailable);
    lv_obj_set_hidden(state->retry_button, !unavailable);
    _player_meta(state, unavailable ? "服务异常" : failed ? music_ui_failure_text(status->failure) : "暂无播放",
                 unavailable || failed ? APP_UI_STATUS_ERROR : APP_UI_STATUS_NEUTRAL);

    const music_home_snapshot_t *home = NULL;
    if (!unavailable && music_service_home_acquire(&home) == ESP_ERR_NOT_FOUND &&
            !state->requested_home)
    {
        state->requested_home = true;
        (void)music_service_refresh_home(false);
    }
    const music_playlist_t *daily = _player_shortcut(home, true);
    const music_playlist_t *liked = _player_shortcut(home, false);
    const bool show_daily = daily != NULL && music_ui_playlist_ref_valid(&daily->ref);
    lv_obj_set_hidden(state->daily, !show_daily);
    if (show_daily)
    {
        const bool has_title = daily->title[0] != '\0' && strcmp(daily->title, "每日推荐") != 0;
        lv_obj_set_hidden(state->daily_title, !has_title);
        app_ui_label_set_text_if(state->daily_title, daily->title);
    }
    lv_obj_set_hidden(state->liked, liked == NULL || !music_ui_playlist_ref_valid(&liked->ref));
    if (home != NULL)
    {
        music_service_home_release(home);
    }
}

static void _player_update_mode(music_player_state_t *state, music_play_mode_t mode)
{
    if (state->shown_mode == mode)
    {
        return;
    }
    state->shown_mode = mode;
    lv_label_set_text(state->mode_label, music_ui_mode_text(mode));
    uint32_t image_id = APP_IMAGE_MUSIC_SEQUENTIAL;
    switch (mode)
    {
    case MUSIC_PLAY_MODE_REPEAT_ALL:
        image_id = APP_IMAGE_UI_LOOP;
        break;
    case MUSIC_PLAY_MODE_REPEAT_ONE:
        image_id = APP_IMAGE_MUSIC_REPEAT_ONE;
        break;
    case MUSIC_PLAY_MODE_SHUFFLE:
        image_id = APP_IMAGE_MUSIC_SHUFFLE;
        break;
    default:
        break;
    }
    const lv_image_dsc_t *icon = NULL;
    if (app_manager_get_image(image_id, &icon) == ESP_OK && icon != NULL)
    {
        lv_image_set_src(state->mode_icon, icon);
    }
    lv_obj_set_hidden(state->mode_icon, icon == NULL);
}

static void _player_update_transport(music_player_state_t *state,
                                     const music_player_status_t *status)
{
    const bool retry = music_ui_can_retry_playback(status);
    const bool enabled = music_ui_can_toggle_playback(status) || retry;
    const bool playing = status->state == MUSIC_PLAYBACK_PLAYING;
    const bool busy = status->state == MUSIC_PLAYBACK_BUFFERING;
    const uint32_t icon = retry ? APP_IMAGE_UI_REFRESH :
                          playing ? APP_IMAGE_MUSIC_PAUSE : APP_IMAGE_MUSIC_PLAY;
    const bool was_enabled = !lv_obj_has_state(state->play_button, LV_STATE_DISABLED);
    if (state->shown_icon != icon || was_enabled != enabled)
    {
        music_ui_set_plain_icon_button(state->play_button, icon,
                                       retry ? LV_SYMBOL_REFRESH : playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY,
                                       retry ? 36 : 48, enabled ? MUSIC_COLOR_BACKGROUND : MUSIC_COLOR_MUTED);
        lv_obj_set_style_bg_color(state->play_button,
                                  lv_color_hex(enabled ? MUSIC_COLOR_MINT : MUSIC_COLOR_PANEL), 0);
        music_ui_set_button_enabled(state->play_button, enabled);
        state->shown_icon = icon;
    }
    music_ui_set_button_busy(state->play_button, busy);
    music_ui_set_button_enabled(state->previous_button, music_ui_can_step(status, false));
    music_ui_set_button_enabled(state->next_button, music_ui_can_step(status, true));
    _player_update_mode(state, status->mode);
}

/* Return whether the transport still owns the page. A sheet action can
 * arrive after the service changes but before the next player event. */
static bool _player_update(music_player_state_t *state)
{
    music_service_status_t account;
    if (music_service_get_status(&account) == ESP_OK &&
            (account.state == MUSIC_SERVICE_STATE_LOGGED_OUT || music_ui_login_required(&account) ||
             music_ui_storage_failure(&account)))
    {
        _player_dismiss(state);
        if (!state->routed_login || (lv_tick_get() - state->routed_login_ms >= 2000U &&
                                     app_page_is_actived(APP_MANAGER_ID_MUSIC, MUSIC_PAGE_PLAYER)))
        {
            state->routed_login = true;
            state->routed_login_ms = lv_tick_get();
            (void)music_ui_reset_to_login();
        }
        return false;
    }
    music_player_status_t status;
    const bool unavailable = music_service_get_player_status(&status) != ESP_OK;
    if (unavailable || status.state == MUSIC_PLAYBACK_IDLE ||
            (status.title[0] == '\0' && status.state != MUSIC_PLAYBACK_BUFFERING))
    {
        _player_browse_update(state, unavailable ? NULL : &status);
        return false;
    }

    state->requested_home = false;
    state->service_retry = false;
    lv_obj_set_hidden(state->browse, true);
    lv_obj_set_hidden(state->play_view, false);
    lv_obj_set_hidden(state->queue_button, true);
    lv_obj_set_hidden(state->menu_button, false);
    app_ui_label_set_text_if(state->context_label, music_ui_playback_text(status.state));
    const bool loading = status.title[0] == '\0';
    app_ui_label_set_text_if(state->title_label, loading ? "正在加载歌曲" : status.title);
    app_ui_label_set_text_if(state->artist_label, loading ? "" :
                             status.artist[0] == '\0' ? "未知歌手" : status.artist);
    _player_set_scroll_active(state, true);
    if (loading)
    {
        _player_meta(state, "QQ 音乐", APP_UI_STATUS_NEUTRAL);
    }
    else if (status.state == MUSIC_PLAYBACK_ERROR)
    {
        const bool interrupted = status.failure == MUSIC_SERVICE_FAILURE_NETWORK &&
                                 music_ui_can_retry_playback(&status);
        _player_meta(state, interrupted ? "网络中断，点按重试" : music_ui_failure_text(status.failure),
                     APP_UI_STATUS_ERROR);
    }
    else
    {
        char queue[MUSIC_UI_QUEUE_TEXT_BYTES];
        char meta[80];
        music_ui_queue_text(&status, queue, sizeof(queue));
        (void)snprintf(meta, sizeof(meta), "%s%s%s", queue, queue[0] != '\0' ? " · " : "",
                       music_ui_quality_text(status.quality));
        _player_meta(state, status.queue_count >= 1000U && queue[0] != '\0' ? queue : meta,
                     APP_UI_STATUS_NEUTRAL);
    }
    _player_update_cover(state, status.cover_url);
    music_ui_set_button_enabled(lv_obj_get_parent(state->lyric_current), !loading);
    if (loading)
    {
        app_ui_label_set_text_if(state->lyric_previous, "");
        app_ui_label_set_text_if(state->lyric_current, "");
        app_ui_label_set_text_if(state->lyric_next, "");
    }
    else
    {
        _player_update_lyrics(state, &status);
    }
    _player_set_progress(state, &status);
    _player_update_transport(state, &status);
    return true;
}

static void _player_refresh_volume(music_player_state_t *state)
{
    bool muted;
    if (audio_service_get_mute(&muted) != ESP_OK || muted == state->muted)
    {
        return;
    }
    state->muted = muted;
    const uint32_t icon = muted ? APP_IMAGE_UI_MUTE : APP_IMAGE_UI_VOLUME;
    const char *symbol = muted ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX;
    music_ui_set_plain_icon_button(state->browse_volume, icon, symbol, 28, MUSIC_COLOR_INK);
    music_ui_set_plain_icon_button(state->player_volume, icon, symbol, 28, MUSIC_COLOR_MUTED);
}

static void _player_timer_cb(lv_timer_t *timer)
{
    music_player_state_t *state = lv_timer_get_user_data(timer);
    _player_refresh_volume(state);
    _player_update(state);
}

static void _player_event_cb(event_bus_msg_id_t msg_id, uint32_t sub_type,
                             const void *payload, size_t payload_size, void *user_data)
{
    (void)msg_id;
    music_player_state_t *state = user_data;
    if (sub_type == MUSIC_SERVICE_MSG_SUB_TYPE_IMAGE && payload != NULL &&
            payload_size == sizeof(music_service_event_t))
    {
        const music_service_event_t *event = payload;
        if (!state->cover_pending || event->token != state->cover_token)
        {
            return;
        }
        state->cover_pending = false;
        if (event->failure == MUSIC_SERVICE_FAILURE_NONE)
        {
            music_player_status_t status;
            if (music_service_get_player_status(&status) == ESP_OK &&
                    music_ui_url_token(status.cover_url) == state->cover_token)
            {
                (void)music_ui_cover_accept_event(&state->cover, state->cover_token,
                                                  status.cover_url, event);
            }
        }
    }
    _player_update(state);
}

static void _player_play_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    music_player_status_t status;
    if (music_service_get_player_status(&status) == ESP_OK)
    {
        const esp_err_t result = music_ui_can_retry_playback(&status) ?
                                 music_service_queue_play(status.queue_index) : music_service_play_pause();
        _player_notice(state, result == ESP_OK ? NULL : result == ESP_ERR_TIMEOUT ?
                       "播放请求超时" : "播放操作失败");
    }
    _player_update(state);
}

static void _player_step_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    const bool forward = lv_event_get_current_target(event) == state->next_button;
    const esp_err_t result = forward ? music_service_next() : music_service_prev();
    _player_notice(state, result == ESP_OK ? NULL : "切歌失败，请重试");
    _player_update(state);
}

static void _player_mode_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    if (!_player_update(state))
    {
        return;
    }
    const esp_err_t result = music_service_set_mode(music_ui_next_mode(state->shown_mode));
    _player_notice(state, result == ESP_OK ? NULL : "切换模式失败");
    _player_update(state);
}

static void _player_close_clicked(lv_event_t *event)
{
    _player_dismiss(lv_event_get_user_data(event));
}

static void _player_stop_confirm(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    if (!_player_update(state))
    {
        return;
    }
    _player_dismiss(state);
    _player_notice(state, music_service_stop() == ESP_OK ? NULL : "停止播放失败");
    _player_update(state);
}

static void _player_stop_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    if (!_player_update(state))
    {
        return;
    }
    _player_dismiss(state);
    state->sheet = app_ui_sheet_open(state->root, "停止播放？", "停止后将清空播放列表。");
    (void)app_ui_sheet_add_action(state->sheet, "停止播放", true, _player_stop_confirm, state);
    (void)app_ui_sheet_add_action(state->sheet, "取消", false, _player_close_clicked, state);
}

static void _player_info_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    music_player_status_t status;
    if (music_service_get_player_status(&status) != ESP_OK || status.title[0] == '\0')
    {
        return;
    }
    char duration[16];
    char detail[MUSIC_SERVICE_ARTIST_BYTES + 48];
    music_ui_format_time(status.duration_ms, duration, sizeof(duration));
    (void)snprintf(detail, sizeof(detail), "%s\n%s · %s",
                   status.artist[0] == '\0' ? "未知歌手" : status.artist,
                   music_ui_quality_text(status.quality), status.duration_ms != 0U ? duration : "--:--");
    state->sheet = app_ui_sheet_open(state->root, status.title, detail);
    (void)app_ui_sheet_add_icon(state->sheet, APP_IMAGE_UI_CLOSE, LV_SYMBOL_CLOSE,
                                APP_UI_BUTTON_SECONDARY, _player_close_clicked, state);
}

static void _player_volume_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    if (app_manager_level_editor_open_async(APP_MANAGER_LEVEL_VOLUME) != ESP_OK)
    {
        _player_notice(state, "音量调节暂不可用");
    }
}

static void _player_browse_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_target_obj(event);
    esp_err_t result;
    if (target == state->retry_button && state->service_retry)
    {
        result = music_service_retry();
    }
    else if (target == state->daily || target == state->liked)
    {
        const music_home_snapshot_t *home = NULL;
        result = music_service_home_acquire(&home);
        if (result == ESP_OK)
        {
            const music_playlist_t *playlist = _player_shortcut(home, target == state->daily);
            result = playlist != NULL && music_ui_playlist_ref_valid(&playlist->ref) ?
                     music_ui_open_playlist(&playlist->ref) : ESP_ERR_NOT_FOUND;
            music_service_home_release(home);
        }
    }
    else
    {
        result = music_ui_open_sidebar();
    }
    _player_notice(state, result == ESP_OK ? NULL : state->service_retry ? "重试失败" : "歌单暂不可用");
    _player_update(state);
}

static void _player_queue_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    if (lv_event_get_current_target(event) != state->queue_button && !_player_update(state))
    {
        return;
    }
    _player_dismiss(state);
    (void)music_ui_open_queue();
}

static void _player_lyrics_clicked(lv_event_t *event)
{
    (void)event;
    (void)music_ui_open_lyrics();
}

static void _player_create_daily(music_player_state_t *state)
{
    lv_obj_t *daily = _player_button(state->browse, LV_FLEX_FLOW_COLUMN, _player_browse_clicked, state);
    state->daily = daily;
    lv_obj_set_style_radius(daily, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_opa(daily, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(daily, lv_color_hex(MUSIC_COLOR_PANEL), 0);
    lv_obj_set_style_pad_all(daily, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(daily, APP_UI_GAP, 0);
    lv_obj_t *heading = _player_box(daily, LV_FLEX_FLOW_ROW, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(heading, APP_UI_GAP_TIGHT, 0);
    app_ui_icon_set_color(music_ui_image(heading, APP_IMAGE_MUSIC_DAILY, LV_SYMBOL_IMAGE, 28),
                          MUSIC_COLOR_MINT);
    (void)music_ui_line_label(heading, "每日推荐", APP_THEME_FONT_SMALL, MUSIC_COLOR_MINT, 0);
    app_ui_icon_set_color(music_ui_image(heading, APP_IMAGE_UI_CHEVRON_RIGHT, LV_SYMBOL_RIGHT, 20),
                          MUSIC_COLOR_FAINT);
    state->daily_title = music_ui_line_label(daily, "", APP_THEME_FONT_HEAD, MUSIC_COLOR_INK,
        LV_PCT(100));
}

static void _player_create_browse(music_player_state_t *state, lv_obj_t *parent)
{
    lv_obj_t *browse = _player_box(parent, LV_FLEX_FLOW_COLUMN, 0);
    state->browse = browse;
    lv_obj_set_flex_grow(browse, 1);
    lv_obj_set_style_pad_row(browse, APP_UI_GAP, 0);
    lv_obj_t *intro = _player_box(browse, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(intro, 1);
    lv_obj_set_style_pad_row(intro, APP_UI_GAP_TIGHT, 0);
    state->browse_title = music_ui_row_label(intro, "", APP_THEME_FONT_HEAD,
        MUSIC_COLOR_INK, LV_SIZE_CONTENT);
    state->retry_button = music_ui_retry_button(intro, _player_browse_clicked, state);
    _player_create_daily(state);
    state->liked = music_ui_add_nav_row(browse, APP_IMAGE_MUSIC_HEART, LV_SYMBOL_AUDIO,
                                        "我喜欢的音乐", NULL, _player_browse_clicked, state, false);
    lv_obj_t *row = app_ui_button_row_create(browse, APP_UI_BUTTON_HEIGHT);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    state->browse_action = app_ui_button_create(row, "全部歌单", _player_browse_clicked, state);
    app_ui_button_set_kind(state->browse_action, APP_UI_BUTTON_PRIMARY);
    lv_obj_set_style_bg_color(state->browse_action, lv_color_hex(MUSIC_COLOR_MINT_PRESSED), LV_STATE_PRESSED);
    state->browse_volume = music_ui_plain_icon_button(row, APP_IMAGE_UI_VOLUME, LV_SYMBOL_VOLUME_MAX,
        MUSIC_UI_CONTROL_SIZE, 28, MUSIC_COLOR_INK,
        _player_volume_clicked, state);
}

static void _player_create_mode(music_player_state_t *state, lv_obj_t *details)
{
    lv_obj_t *mode = _player_button(details, LV_FLEX_FLOW_ROW, _player_mode_clicked, state);
    lv_obj_set_size(mode, LV_SIZE_CONTENT, MUSIC_UI_CONTROL_SIZE);
    lv_obj_set_style_radius(mode, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(mode, lv_color_hex(MUSIC_COLOR_TINT), 0);
    lv_obj_set_style_bg_opa(mode, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(mode, 14, 0);
    lv_obj_set_style_pad_column(mode, 6, 0);
    state->mode_icon = lv_image_create(mode);
    lv_obj_set_size(state->mode_icon, 28, 28);
    app_ui_make_passive(state->mode_icon, false);
    app_ui_icon_set_color(state->mode_icon, MUSIC_COLOR_MINT);
    state->mode_label = music_ui_row_label(mode, "", APP_THEME_FONT_SMALL,
                                           MUSIC_COLOR_MINT, LV_SIZE_CONTENT);
}

static void _player_create_track(music_player_state_t *state, lv_obj_t *parent)
{
    lv_obj_t *heading = _player_button(parent, LV_FLEX_FLOW_ROW, _player_info_clicked, state);
    lv_obj_set_style_pad_column(heading, APP_UI_GAP, 0);
    /* Keep a short title stationary even on the narrower panel. */
    const int32_t width = lv_display_get_horizontal_resolution(lv_obj_get_display(heading));
    const int32_t size = width < 352 ? 96 : 120;
    music_ui_cover_create(&state->cover, heading, LV_SYMBOL_AUDIO, size);
    lv_obj_set_style_bg_color(state->cover.frame, lv_color_hex(MUSIC_COLOR_PANEL), 0);
    lv_obj_t *details = _player_box(heading, LV_FLEX_FLOW_COLUMN, LV_SIZE_CONTENT);
    lv_obj_set_width(details, 0);
    lv_obj_set_flex_grow(details, 1);
    lv_obj_set_flex_align(details, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(details, 5, 0);
    state->title_label = _player_scroll_summary(details, APP_THEME_FONT_HEAD,
        MUSIC_COLOR_INK, LV_TEXT_ALIGN_LEFT);
    state->artist_label = _player_scroll_summary(details, APP_THEME_FONT_SMALL,
        MUSIC_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
    _player_create_mode(state, details);
    lv_obj_t *lyrics = _player_button(parent, LV_FLEX_FLOW_COLUMN, _player_lyrics_clicked, state);
    lv_obj_set_height(lyrics, 0);
    lv_obj_set_flex_grow(lyrics, 1);
    lv_obj_set_style_pad_row(lyrics, 6, 0);
    state->lyric_previous = _player_lyric_summary(lyrics, APP_THEME_FONT_SMALL,
        MUSIC_COLOR_FAINT, LV_TEXT_ALIGN_CENTER);
    state->lyric_current = _player_lyric_summary(lyrics, APP_THEME_FONT_BODY,
        MUSIC_COLOR_MINT, LV_TEXT_ALIGN_CENTER);
    state->lyric_next = _player_lyric_summary(lyrics, APP_THEME_FONT_SMALL,
        MUSIC_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);

    lv_obj_t *time = _player_box(parent, LV_FLEX_FLOW_ROW, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(time, APP_UI_GAP, 0);
    state->position_label = music_ui_row_label(time, "0:00", APP_THEME_FONT_SMALL,
        MUSIC_COLOR_MUTED, LV_SIZE_CONTENT);
    lv_obj_t *bar = lv_bar_create(time);
    state->progress_bar = bar;
    lv_obj_set_size(bar, 0, 6);
    lv_obj_set_flex_grow(bar, 1);
    lv_bar_set_range(bar, 0, MUSIC_PLAYER_PROGRESS_MAX);
    lv_obj_set_style_bg_color(bar, lv_color_hex(MUSIC_COLOR_TRACK), 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(MUSIC_COLOR_MINT), LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    app_ui_make_passive(bar, false);
    state->duration_label = music_ui_row_label(time, "--:--", APP_THEME_FONT_SMALL,
        MUSIC_COLOR_MUTED, LV_SIZE_CONTENT);
}

static void _player_options_clicked(lv_event_t *event)
{
    music_player_state_t *state = lv_event_get_user_data(event);
    state->sheet = app_ui_options_open(state->root, "播放选项", _player_close_clicked, state);
    if (state->sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->sheet, "播放队列", false, _player_queue_clicked, state);
    (void)app_ui_sheet_add_action(state->sheet, "停止播放", true, _player_stop_clicked, state);
    _player_update(state);
}

static void _player_create_controls(music_player_state_t *state, lv_obj_t *parent)
{
    lv_obj_t *transport = _player_box(parent, LV_FLEX_FLOW_ROW, MUSIC_UI_PLAY_SIZE);
    lv_obj_set_flex_align(transport, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    state->player_volume = music_ui_plain_icon_button(transport, APP_IMAGE_UI_VOLUME, LV_SYMBOL_VOLUME_MAX,
        MUSIC_UI_CONTROL_SIZE, 28, MUSIC_COLOR_MUTED, _player_volume_clicked, state);
    state->previous_button = music_ui_plain_icon_button(transport, APP_IMAGE_MUSIC_PREV,
        LV_SYMBOL_PREV, MUSIC_UI_CONTROL_SIZE, 40, MUSIC_COLOR_INK,
        _player_step_clicked, state);
    state->play_button = music_ui_plain_icon_button(transport, APP_IMAGE_MUSIC_PLAY,
        LV_SYMBOL_PLAY, MUSIC_UI_PLAY_SIZE, 48, MUSIC_COLOR_BACKGROUND,
        _player_play_clicked, state);
    lv_obj_set_style_bg_opa(state->play_button, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(state->play_button, LV_OPA_COVER, LV_STATE_DISABLED);
    lv_obj_set_style_bg_color(state->play_button, lv_color_hex(MUSIC_COLOR_MINT_PRESSED),
                              LV_STATE_PRESSED);
    state->next_button = music_ui_plain_icon_button(transport, APP_IMAGE_MUSIC_NEXT,
        LV_SYMBOL_NEXT, MUSIC_UI_CONTROL_SIZE, 40, MUSIC_COLOR_INK,
        _player_step_clicked, state);
    (void)music_ui_plain_icon_button(transport, APP_IMAGE_UI_MORE, LV_SYMBOL_LIST,
                                     MUSIC_UI_CONTROL_SIZE, 28, MUSIC_COLOR_MUTED,
                                     _player_options_clicked, state);
}

static void _player_mount(const app_manager_page_context_t *context)
{
    music_player_state_t *state = context->state;
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    state->shown_progress = -1;
    state->shown_mode = UINT8_MAX;
    state->root = app_ui_root_create(context->screen, MUSIC_COLOR_BACKGROUND);
    if (state->root == NULL)
    {
        return;
    }
    app_ui_palette_bind(state->root, &music_palette);
    lv_obj_t *body = _player_box(state->root, LV_FLEX_FLOW_COLUMN, LV_PCT(100));
    lv_obj_set_style_pad_left(body, APP_UI_PAGE_MARGIN, 0);
    lv_obj_set_style_pad_right(body, APP_UI_PAGE_MARGIN, 0);
    lv_obj_set_style_pad_top(body, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_bottom(body, APP_UI_PAGE_MARGIN, 0);
    app_ui_apply_safe_padding(body, true, true, true);
    lv_obj_set_style_pad_row(body, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *top = _player_box(body, LV_FLEX_FLOW_ROW, MUSIC_UI_CONTROL_SIZE);
    (void)app_ui_back_create(top, MUSIC_COLOR_INK);
    lv_obj_t *caption = _player_box(top, LV_FLEX_FLOW_ROW_WRAP, LV_SIZE_CONTENT);
    lv_obj_set_flex_align(caption, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(caption, APP_UI_GAP, 0);
    lv_obj_set_width(caption, 0);
    lv_obj_set_flex_grow(caption, 1);
    state->context_label = music_ui_row_label(caption, "QQ 音乐", APP_THEME_FONT_SMALL,
        MUSIC_COLOR_INK, LV_SIZE_CONTENT);
    state->meta_label = music_ui_row_label(caption, "", APP_THEME_FONT_SMALL,
                                           MUSIC_COLOR_MUTED, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(state->meta_label, LV_PCT(100), 0);
    state->queue_button = music_ui_icon_button(top, APP_IMAGE_MUSIC_QUEUE, LV_SYMBOL_LIST,
        MUSIC_UI_CONTROL_SIZE, _player_queue_clicked, state);
    state->menu_button = music_ui_icon_button(top, APP_IMAGE_MUSIC_MENU, LV_SYMBOL_LIST,
        MUSIC_UI_CONTROL_SIZE, _player_browse_clicked, state);
    _player_create_browse(state, body);
    state->play_view = _player_box(body, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(state->play_view, 1);
    lv_obj_set_style_pad_row(state->play_view, APP_UI_GAP_TIGHT, 0);
    _player_create_track(state, state->play_view);
    _player_create_controls(state, state->play_view);
    lv_obj_set_hidden(state->play_view, true);
    lv_obj_set_hidden(state->browse, true);
}

static void _player_resume(const app_manager_page_context_t *context)
{
    music_player_state_t *state = context->state;
    if (state->root == NULL)
    {
        return;
    }
    state->routed_login = false;
    state->requested_home = false;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        (void)event_bus_subscribe(MUSIC_SERVICE_MSG, EVENT_BUS_SUB_TYPE_ANY,
                                  _player_event_cb, state, EVENT_BUS_DISPATCH_UI, &state->subscription);
    }
    state->timer = lv_timer_create(_player_timer_cb, 250U, state);
    _player_refresh_volume(state);
    _player_update(state);
}

static esp_err_t _player_pause(const app_manager_page_context_t *context)
{
    music_player_state_t *state = context->state;
    _player_set_scroll_active(state, false);
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    esp_err_t err = ESP_OK;
    if (state->subscription != EVENT_BUS_SUB_HANDLE_INVALID)
    {
        err = event_bus_unsubscribe(state->subscription);
        if (err == ESP_OK)
        {
            state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
        }
    }
    _player_dismiss(state);
    _player_reset_cover(state);
    music_ui_set_button_busy(state->play_button, false);
    music_lyrics_view_reset(&state->lyrics);
    return err;
}

static void _player_unmount(const app_manager_page_context_t *context)
{
    music_player_state_t *state = context->state;
    lv_obj_delete(state->root);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_player_ops =
{
    .mount = _player_mount,
    .resume = _player_resume,
    .pause = _player_pause,
    .unmount = _player_unmount,
};

const app_manager_page_definition_t music_player_page_definition =
{
    .ops = &s_player_ops,
    .memory_size = sizeof(music_player_state_t),
};
