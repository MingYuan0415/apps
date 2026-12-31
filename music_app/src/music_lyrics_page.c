#include "music_app_internal.h"

#include "event_bus.h"
#include "music_lyrics_view.h"

#include <string.h>

typedef struct music_lyrics_state
{
    app_ui_page_t page;
    lv_obj_t *title;
    lv_obj_t *artist;
    lv_obj_t *panel;
    lv_obj_t *lines[MUSIC_UI_LYRIC_LINES];
    lv_obj_t *navigation;
    lv_obj_t *previous;
    lv_obj_t *follow;
    lv_obj_t *next;
    lv_obj_t *status;
    lv_obj_t *retry;
    lv_obj_t *play;
    lv_timer_t *timer;
    event_bus_sub_handle_t subscription;
    music_lyrics_view_t view;
    size_t start;
    size_t current;
    uint32_t shown_icon;
    bool browsing;
} music_lyrics_state_t;

_Static_assert(sizeof(music_lyrics_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Music lyrics state exceeds the page arena");

static void _lyrics_poll(music_lyrics_state_t *state);

static void _lyrics_message(music_lyrics_state_t *state, const char *text, bool retry)
{
    state->current = SIZE_MAX;
    state->browsing = false;
    lv_obj_set_hidden(state->panel, true);
    lv_obj_set_hidden(state->navigation, true);
    app_ui_set_status_text(state->status, text, retry ? APP_UI_STATUS_WARNING : APP_UI_STATUS_NEUTRAL);
    lv_obj_set_hidden(state->status, false);
    lv_obj_set_hidden(state->retry, !retry);
}

static void _lyrics_navigation(music_lyrics_state_t *state)
{
    const size_t count = state->view.snapshot->line_count;
    const bool single = count <= MUSIC_UI_LYRIC_LINES;
    lv_obj_set_hidden(state->navigation, single && !state->browsing);
    lv_obj_set_hidden(state->previous, single);
    lv_obj_set_hidden(state->next, single);
    music_ui_set_button_enabled(state->previous, state->start > 0U);
    music_ui_set_button_enabled(state->next, state->start + MUSIC_UI_LYRIC_LINES < count);
    app_ui_button_set_text(state->follow, state->browsing ? "回到当前" : "暂停跟随");
    app_ui_button_set_kind(state->follow, state->browsing ? APP_UI_BUTTON_PRIMARY : APP_UI_BUTTON_SECONDARY);
    lv_obj_set_style_bg_color(state->follow, lv_color_hex(state->browsing ? MUSIC_COLOR_MINT : MUSIC_COLOR_PANEL), 0);
    lv_obj_set_style_bg_color(state->follow, lv_color_hex(state->browsing ? MUSIC_COLOR_MINT_PRESSED :
            MUSIC_COLOR_PRESSED), LV_STATE_PRESSED);
}

static void _lyrics_show_window(music_lyrics_state_t *state)
{
    const music_lyric_snapshot_t *snapshot = state->view.snapshot;
    lv_obj_set_hidden(state->status, true);
    lv_obj_set_hidden(state->retry, true);
    lv_obj_set_hidden(state->panel, false);
    _lyrics_navigation(state);
    for (size_t slot = 0U; slot < MUSIC_UI_LYRIC_LINES; ++slot)
    {
        const size_t line = state->start + slot;
        lv_obj_t *label = state->lines[slot];
        lv_obj_set_hidden(label, line >= snapshot->line_count);
        if (line >= snapshot->line_count)
        {
            continue;
        }
        const bool active = !state->browsing && line == state->current;
        const bool past = !state->browsing && line < state->current;
        const uint32_t color = active ? MUSIC_COLOR_MINT :
                               past ? MUSIC_COLOR_FAINT : MUSIC_COLOR_MUTED;
        lv_obj_set_style_text_font(label, app_ui_font(active ? APP_THEME_FONT_HEAD :
                APP_THEME_FONT_SMALL), 0);
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
        const char *text = snapshot->lines[line].text;
        app_ui_label_set_text_if(label, text[0] != '\0' ? text : "·");
    }
    lv_obj_update_layout(state->panel);
    int32_t target = 0;
    if (!state->browsing)
    {
        lv_obj_t *active = state->lines[state->current - state->start];
        const int32_t space = lv_obj_get_height(state->panel) - lv_obj_get_height(active);
        target = lv_obj_get_y(active) - (space > 0 ? space / 2 : 0);
    }
    lv_obj_scroll_to_y(state->panel, target, LV_ANIM_OFF);
}

static void _lyrics_scroll_begin(lv_event_t *event)
{
    music_lyrics_state_t *state = lv_event_get_user_data(event);
    lv_indev_t *input = lv_indev_active();
    if (state->view.snapshot != NULL && !state->browsing && input != NULL &&
            lv_indev_get_scroll_obj(input) == state->panel)
    {
        state->browsing = true;
        _lyrics_navigation(state);
    }
}

static void _lyrics_navigate(lv_event_t *event)
{
    music_lyrics_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_target_obj(event);
    if (state->view.snapshot == NULL)
    {
        return;
    }
    if (target == state->follow)
    {
        if (state->browsing)
        {
            state->browsing = false;
            state->current = SIZE_MAX;
            _lyrics_poll(state);
        }
        else
        {
            state->browsing = true;
            _lyrics_navigation(state);
        }
        return;
    }
    if (target == state->previous)
    {
        state->start = state->start > MUSIC_UI_LYRIC_LINES ? state->start - MUSIC_UI_LYRIC_LINES : 0U;
    }
    else
    {
        state->start += MUSIC_UI_LYRIC_LINES;
    }
    state->browsing = true;
    _lyrics_show_window(state);
}

static void _lyrics_retry_clicked(lv_event_t *event)
{
    music_lyrics_state_t *state = lv_event_get_user_data(event);
    music_service_status_t service;
    if (music_service_get_status(&service) != ESP_OK || service.state == MUSIC_SERVICE_STATE_ERROR)
    {
        (void)music_service_retry();
    }
    music_lyrics_view_retry(&state->view);
    _lyrics_poll(state);
}

static void _lyrics_poll(music_lyrics_state_t *state)
{
    music_player_status_t status;
    if (music_service_get_player_status(&status) != ESP_OK)
    {
        app_ui_label_set_text_if(state->title, "");
        app_ui_label_set_text_if(state->artist, "");
        music_ui_set_button_enabled(state->play, false);
        music_ui_set_button_busy(state->play, false);
        _lyrics_message(state, "播放服务不可用", true);
        return;
    }
    const bool has_track = status.title[0] != '\0';
    app_ui_label_set_text_if(state->title, has_track ? status.title : "暂无播放");
    app_ui_label_set_text_if(state->artist, !has_track ? "" :
                             status.artist[0] == '\0' ? "未知歌手" : status.artist);
    const bool playing = status.state == MUSIC_PLAYBACK_PLAYING;
    const uint32_t icon = playing ? APP_IMAGE_MUSIC_PAUSE : APP_IMAGE_MUSIC_PLAY;
    if (state->shown_icon != icon)
    {
        music_ui_set_plain_icon_button(state->play, icon, playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY,
                                       32, MUSIC_COLOR_INK);
        state->shown_icon = icon;
    }
    music_ui_set_button_enabled(state->play, music_ui_can_toggle_playback(&status));
    music_ui_set_button_busy(state->play, status.state == MUSIC_PLAYBACK_BUFFERING);

    const bool changed = music_lyrics_view_poll(&state->view, has_track ? &status : NULL, lv_tick_get());
    const music_lyric_snapshot_t *snapshot = state->view.snapshot;
    if (snapshot == NULL || snapshot->line_count == 0U)
    {
        const char *text = !has_track ? "播放歌曲后显示歌词" :
                           state->view.failed ? "歌词加载失败" :
                           state->view.loading ? "正在加载歌词…" : "暂无歌词";
        _lyrics_message(state, text, state->view.failed);
        return;
    }
    if (changed)
    {
        state->browsing = false;
    }
    const size_t current = music_ui_lyric_index_at(snapshot, status.position_ms);
    if (!state->browsing && (changed || current != state->current))
    {
        state->current = current;
        state->start = music_ui_lyric_window_start(snapshot->line_count, current);
        _lyrics_show_window(state);
    }
}

static void _lyrics_timer_cb(lv_timer_t *timer)
{
    music_service_status_t service;
    if (music_service_get_status(&service) != ESP_OK || !music_ui_guard_session(&service))
    {
        _lyrics_poll(lv_timer_get_user_data(timer));
    }
}

static void _lyrics_event_cb(event_bus_msg_id_t msg_id, uint32_t sub_type,
                             const void *payload, size_t payload_size, void *user_data)
{
    (void)msg_id;
    (void)sub_type;
    (void)payload;
    (void)payload_size;
    _lyrics_poll(user_data);
}

static void _lyrics_play_clicked(lv_event_t *event)
{
    music_lyrics_state_t *state = lv_event_get_user_data(event);
    if (music_service_play_pause() != ESP_OK)
    {
        app_ui_set_status_text(state->status, "播放操作失败", APP_UI_STATUS_WARNING);
        lv_obj_set_hidden(state->status, false);
        return;
    }
    lv_obj_set_hidden(state->status, true);
    _lyrics_poll(state);
}

static lv_obj_t *_lyrics_summary(lv_obj_t *parent, app_theme_font_id_t font, uint32_t color)
{
    lv_obj_t *label = music_ui_scroll_label(parent, "", font, color,
                                            LV_PCT(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
    return label;
}

static void _lyrics_mount(const app_manager_page_context_t *context)
{
    music_lyrics_state_t *state = context->state;
    state->subscription = EVENT_BUS_SUB_HANDLE_INVALID;
    app_ui_page_create_task(&state->page, NULL, APP_UI_PAGE_FOCUS);
    app_ui_page_set_palette(&state->page, &music_palette);
    state->play = music_ui_plain_icon_button(state->page.header, APP_IMAGE_MUSIC_PLAY,
        LV_SYMBOL_PLAY, MUSIC_UI_CONTROL_SIZE, 32,
        MUSIC_COLOR_INK, _lyrics_play_clicked, state);
    lv_obj_set_style_bg_color(state->play, lv_color_hex(MUSIC_COLOR_PANEL), 0);
    lv_obj_set_style_bg_opa(state->play, LV_OPA_COVER, 0);
    lv_obj_t *content = state->page.content;
    lv_obj_set_style_pad_top(state->page.header,
                             app_ui_safe_edge(APP_UI_SAFE_TOP, APP_UI_GAP_TIGHT), 0);
    lv_obj_set_style_pad_row(content, APP_UI_GAP, 0);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *heading = state->page.header_text;
    state->title = _lyrics_summary(heading, APP_THEME_FONT_HEAD, MUSIC_COLOR_INK);
    state->artist = _lyrics_summary(heading, APP_THEME_FONT_SMALL, MUSIC_COLOR_MUTED);

    lv_obj_t *panel = lv_obj_create(content);
    state->panel = panel;
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, LV_PCT(100), 0);
    lv_obj_set_flex_grow(panel, 1);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(panel, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_AUTO);
    app_ui_make_passive(panel, true);
    lv_obj_add_event_cb(panel, _lyrics_scroll_begin, LV_EVENT_SCROLL_BEGIN, state);
    for (size_t slot = 0U; slot < MUSIC_UI_LYRIC_LINES; ++slot)
    {
        state->lines[slot] = music_ui_row_label(panel, "", APP_THEME_FONT_SMALL,
                                                MUSIC_COLOR_MUTED, LV_PCT(100));
        lv_obj_set_style_text_align(state->lines[slot], LV_TEXT_ALIGN_CENTER, 0);
    }
    state->navigation = app_ui_button_row_create(content, MUSIC_UI_CONTROL_SIZE);
    state->previous = music_ui_icon_button(state->navigation, APP_IMAGE_UI_CHEVRON_LEFT,
                                           LV_SYMBOL_LEFT, MUSIC_UI_CONTROL_SIZE, _lyrics_navigate, state);
    state->follow = app_ui_button_create(state->navigation, "暂停跟随", _lyrics_navigate, state);
    lv_obj_set_flex_grow(state->follow, 2);
    state->next = music_ui_icon_button(state->navigation, APP_IMAGE_UI_CHEVRON_RIGHT,
                                       LV_SYMBOL_RIGHT, MUSIC_UI_CONTROL_SIZE, _lyrics_navigate, state);
    lv_obj_set_style_opa(state->previous, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_set_style_opa(state->next, LV_OPA_40, LV_STATE_DISABLED);
    state->status = music_ui_row_label(content, "", APP_THEME_FONT_SMALL, MUSIC_COLOR_MUTED,
                                       LV_PCT(100));
    lv_obj_set_style_text_align(state->status, LV_TEXT_ALIGN_CENTER, 0);
    state->retry = music_ui_retry_button(content, _lyrics_retry_clicked, state);
}

static void _lyrics_resume(const app_manager_page_context_t *context)
{
    music_lyrics_state_t *state = context->state;
    if (state->subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        (void)event_bus_subscribe(MUSIC_SERVICE_MSG, EVENT_BUS_SUB_TYPE_ANY,
                                  _lyrics_event_cb, state, EVENT_BUS_DISPATCH_UI, &state->subscription);
    }
    state->timer = lv_timer_create(_lyrics_timer_cb, 250U, state);
    _lyrics_poll(state);
    music_ui_scroll_label_set_active(state->title, true);
    music_ui_scroll_label_set_active(state->artist, true);
}

static esp_err_t _lyrics_pause(const app_manager_page_context_t *context)
{
    music_lyrics_state_t *state = context->state;
    music_ui_scroll_label_set_active(state->title, false);
    music_ui_scroll_label_set_active(state->artist, false);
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
    music_ui_set_button_busy(state->play, false);
    music_lyrics_view_reset(&state->view);
    return err;
}

static void _lyrics_unmount(const app_manager_page_context_t *context)
{
    music_lyrics_state_t *state = context->state;
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_lyrics_ops =
{
    .mount = _lyrics_mount,
    .resume = _lyrics_resume,
    .pause = _lyrics_pause,
    .unmount = _lyrics_unmount,
};

const app_manager_page_definition_t music_lyrics_page_definition =
{
    .ops = &s_lyrics_ops,
    .memory_size = sizeof(music_lyrics_state_t),
};
