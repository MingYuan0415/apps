#define DBG_TAG "recorder_app"
#include "mt_log.h"

#include "app_ui.h"
#include "recorder_app_internal.h"

/* ---------------------------------------------------------------------------
 * Root page: one fixed control stack, no hide/show layout jumps.
 * ------------------------------------------------------------------------- */

/* The receipt lives for a fixed number of 250 ms polls (~5 s) instead of a
 * wall-clock deadline, so it is deterministic and needs no tick source. */
#define RECORDER_ROOT_RECEIPT_POLLS 20U

const app_ui_palette_t recorder_palette =
{
    .background = RECORDER_COLOR_BACKGROUND,
    .surface = RECORDER_COLOR_SURFACE,
    .sheet = 0x301E32,
    .pressed = RECORDER_COLOR_PRESSED,
    .ink = RECORDER_COLOR_TEXT,
    .muted = RECORDER_COLOR_METADATA,
    .accent = RECORDER_COLOR_ACCENT,
};

typedef struct recorder_root_state
{
    app_ui_page_t page;
    lv_obj_t *duration_label;
    lv_obj_t *status_label;
    lv_obj_t *record_button;
    lv_obj_t *primary_caption;
    lv_obj_t *pause_button;
    lv_obj_t *progress;
    lv_obj_t *meta_label;
    lv_obj_t *library_count_label;
    lv_timer_t *refresh_timer;
    uint32_t last_state;
    esp_err_t local_error; /**< Rejected command the snapshot cannot report. */
    uint32_t last_duration_ms;
    uint32_t receipt_polls;
    bool saved_receipt;
    bool limit_reached;
} recorder_root_state_t;

_Static_assert(sizeof(recorder_root_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Recorder root state exceeds the lifecycle arena slot");

static const char *_root_storage_unmounted(void)
{
    return app_ui_has_internal_storage() ? "内置存储未挂载" : "存储卡未挂载";
}

static void _root_controls(recorder_root_state_t *state, bool active, bool paused, bool playing)
{
    const bool stop = active || playing;
    app_ui_icon_button_set(state->record_button, stop ? APP_IMAGE_UI_STOP : APP_IMAGE_UI_RECORD,
                           stop ? LV_SYMBOL_STOP : LV_SYMBOL_AUDIO, APP_UI_BUTTON_SECONDARY);
    const uint32_t accent = playing ? 0x88DFC9 : 0xFF5174;
    lv_obj_set_style_bg_color(state->record_button,
                              lv_color_hex(stop ? accent : RECORDER_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(state->record_button, lv_color_hex(stop ? 0xFFC0D2 : RECORDER_COLOR_PRESSED),
                              LV_STATE_PRESSED);
    lv_obj_set_style_border_color(state->record_button, lv_color_hex(accent), 0);
    app_ui_icon_button_set_color(state->record_button, stop ? RECORDER_COLOR_BACKGROUND : accent);
    app_ui_label_set_text_if(state->primary_caption, active ? "停止并保存" : "");
    if (active)
    {
        app_ui_icon_button_set(state->pause_button, paused ? APP_IMAGE_UI_PLAY : APP_IMAGE_UI_PAUSE,
                               paused ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE, APP_UI_BUTTON_SECONDARY);
        app_ui_icon_button_set_color(state->pause_button, RECORDER_COLOR_ACCENT);
    }
    lv_obj_set_style_bg_color(state->progress, lv_color_hex(playing ? accent : RECORDER_COLOR_ACCENT),
                              LV_PART_INDICATOR);
}

static void _root_render(recorder_root_state_t *state)
{
    recorder_service_snapshot_t snapshot;
    char text[96];
    if (recorder_service_get_snapshot(&snapshot) != ESP_OK)
    {
        app_ui_label_set_text_if(state->duration_label, "--:--");
        app_ui_set_status_text(state->status_label, "录音服务不可用",
                               APP_UI_STATUS_ERROR);
        app_ui_label_set_text_if(state->meta_label, _root_storage_unmounted());
        lv_bar_set_value(state->progress, 0, LV_ANIM_OFF);
        recorder_ui_set_visible(state->pause_button, false);
        app_ui_label_set_text_if(state->library_count_label, "无法读取");
        lv_obj_add_state(state->record_button, LV_STATE_DISABLED);
        return;
    }

    const bool recording = snapshot.state == RECORDER_SERVICE_RECORDING;
    const bool paused = snapshot.state == RECORDER_SERVICE_PAUSED;
    const bool playing = snapshot.state == RECORDER_SERVICE_PLAYING;
    const bool active = recording || paused;

    /* A finished recording turns into a short receipt instead of vanishing:
     * "已保存 0:07" answers the only question the user has after stopping. */
    if (state->last_state != (uint32_t)snapshot.state &&
            !active && !playing &&
            (state->last_state == (uint32_t)RECORDER_SERVICE_RECORDING ||
             state->last_state == (uint32_t)RECORDER_SERVICE_PAUSED) &&
            snapshot.last_error == ESP_OK && state->last_duration_ms > 0U)
    {
        state->saved_receipt = true;
        state->receipt_polls = RECORDER_ROOT_RECEIPT_POLLS;
        state->limit_reached = snapshot.limit_reached;
    }
    if (state->saved_receipt && state->receipt_polls == 0U)
    {
        state->saved_receipt = false;
        state->limit_reached = false;
    }
    if (state->saved_receipt && state->receipt_polls > 0U)
    {
        --state->receipt_polls;
    }
    if (state->last_state != (uint32_t)snapshot.state)
    {
        _root_controls(state, active, paused, playing);
    }
    recorder_ui_set_visible(state->pause_button, active && !snapshot.operation_pending);
    state->last_state = (uint32_t)snapshot.state;
    if (active || snapshot.duration_ms > 0U)
    {
        state->last_duration_ms = snapshot.duration_ms;
    }

    const uint32_t elapsed = playing ? snapshot.playback_position_ms : snapshot.duration_ms;
    const uint32_t limit = playing ? snapshot.playback_duration_ms : snapshot.max_duration_ms;
    const uint32_t bounded = elapsed < limit ? elapsed : limit;
    const int32_t progress = limit > 0U ? (int32_t)((uint64_t)bounded * 1000U / limit) : 0;
    lv_bar_set_value(state->progress, progress, LV_ANIM_OFF);
    recorder_ui_format_mmss(elapsed, text, sizeof(text));
    app_ui_label_set_text_if(state->duration_label, text);

    const uint32_t library_count = (uint32_t)snapshot.file_count;
    if (!snapshot.storage_ready)
    {
        app_ui_label_set_text_if(state->meta_label, _root_storage_unmounted());
    }
    else if (playing)
    {
        char duration[16];
        recorder_ui_format_mmss(snapshot.playback_duration_ms, duration, sizeof(duration));
        (void)snprintf(text, sizeof(text), "时长 %s", duration);
        app_ui_label_set_text_if(state->meta_label, text);
    }
    else if (active)
    {
        const uint32_t remaining_ms = snapshot.max_duration_ms >
                                      snapshot.duration_ms ?
                                      snapshot.max_duration_ms - snapshot.duration_ms :
                                      0U;
        char remaining[16];
        recorder_ui_format_mmss(remaining_ms, remaining, sizeof(remaining));
        (void)snprintf(text, sizeof(text), "剩余 %s · 上限 %u:%02u",
                       remaining, (unsigned)(snapshot.max_duration_ms / 60000U),
                       (unsigned)((snapshot.max_duration_ms / 1000U) % 60U));
        app_ui_label_set_text_if(state->meta_label, text);
    }
    else if (!snapshot.space_valid)
    {
        (void)snprintf(text, sizeof(text), "空间未知 · 上限 %u:%02u",
                       (unsigned)(snapshot.max_duration_ms / 60000U),
                       (unsigned)((snapshot.max_duration_ms / 1000U) % 60U));
        app_ui_label_set_text_if(state->meta_label, text);
    }
    else
    {
        (void)snprintf(text, sizeof(text), "可用 %llu MB · 上限 %u:%02u",
                       (unsigned long long)(snapshot.free_bytes /
                                            (1024ULL * 1024ULL)),
                       (unsigned)(snapshot.max_duration_ms / 60000U),
                       (unsigned)((snapshot.max_duration_ms / 1000U) % 60U));
        app_ui_label_set_text_if(state->meta_label, text);
    }

    if (snapshot.operation_pending)
    {
        app_ui_set_status_text(state->status_label, "处理中",
                               APP_UI_STATUS_WARNING);
    }
    else if (state->local_error != ESP_OK && (active || playing))
    {
        app_ui_set_status_text(state->status_label, recorder_ui_error_text(state->local_error),
                               APP_UI_STATUS_ERROR);
    }
    else if (recording)
    {
        if (strcmp(lv_label_get_text(state->status_label), "录音中") != 0)
        {
            lv_label_set_text(state->status_label, "录音中");
            lv_obj_set_style_text_color(state->status_label, lv_color_hex(RECORDER_COLOR_ACCENT), 0);
        }
    }
    else if (paused)
    {
        app_ui_set_status_text(state->status_label, "已暂停",
                               APP_UI_STATUS_NEUTRAL);
    }
    else if (playing)
    {
        app_ui_set_status_text(state->status_label, "播放中",
                               APP_UI_STATUS_ACCENT);
    }
    else if (state->saved_receipt)
    {
        char saved[32];
        recorder_ui_format_mmss(state->last_duration_ms, saved, sizeof(saved));
        /* An automatic stop at the configured limit used to look exactly like
         * a manual one; the receipt now says which of the two happened. */
        (void)snprintf(text, sizeof(text), state->limit_reached ?
                       "已保存 %s · 达到上限" : "已保存 %s", saved);
        app_ui_set_status_text(state->status_label, text,
                               state->limit_reached ? APP_UI_STATUS_WARNING :
                               APP_UI_STATUS_SUCCESS);
    }
    else if (!snapshot.storage_ready)
    {
        /* Missing storage outlives any single rejected command. */
        app_ui_set_status_text(state->status_label,
                               app_ui_has_internal_storage() ?
                               "请先在存储管理中初始化或挂载" :
                               "插入存储卡后可以录音",
                               APP_UI_STATUS_WARNING);
    }
    else if (state->local_error != ESP_OK)
    {
        /* A rejected start has no snapshot state of its own; keep the reason
         * visible until the next accepted command. */
        app_ui_set_status_text(state->status_label,
                               recorder_ui_error_text(state->local_error),
                               APP_UI_STATUS_ERROR);
    }
    else if (snapshot.last_error != ESP_OK)
    {
        app_ui_set_status_text(state->status_label,
                               recorder_ui_error_text(snapshot.last_error),
                               APP_UI_STATUS_ERROR);
    }
    else if (snapshot.space_valid && snapshot.max_duration_ms == 0U)
    {
        app_ui_set_status_text(state->status_label, "剩余空间不足",
                               APP_UI_STATUS_WARNING);
    }
    else
    {
        app_ui_set_status_text(state->status_label, "就绪",
                               APP_UI_STATUS_NEUTRAL);
    }

    /* ERROR is a finished operation that failed, not a broken service: the
     * next tap must be able to retry, so it never disables the circle. */
    if (snapshot.operation_pending || (!snapshot.storage_ready && !active && !playing))
    {
        lv_obj_add_state(state->record_button, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_remove_state(state->record_button, LV_STATE_DISABLED);
    }

    /* Only the counters are read here, so a stale index is refreshed explicitly
     * instead of copying every record per poll. A published index can also be
     * stale without being invalid: the card changed while the Page was open
     * (an app wrote or deleted a recording), and without this request the count
     * would keep describing the previous medium forever. */
    const bool index_current = snapshot.index_valid &&
                               snapshot.index_generation == snapshot.storage_generation &&
                               snapshot.index_revision == snapshot.content_revision;
    if (!index_current)
    {
        (void)recorder_service_refresh();
    }
    if (snapshot.index_valid)
    {
        if (library_count == 0U)
        {
            app_ui_label_set_text_if(state->library_count_label, "暂无录音");
        }
        else
        {
            (void)snprintf(text, sizeof(text), "%u 个录音",
                           (unsigned)library_count);
            app_ui_label_set_text_if(state->library_count_label, text);
        }
    }
    else if (!snapshot.storage_ready)
    {
        app_ui_label_set_text_if(state->library_count_label, _root_storage_unmounted());
    }
    else
    {
        app_ui_label_set_text_if(state->library_count_label, "正在读取");
    }
}

static void _root_refresh(lv_timer_t *timer)
{
    _root_render(lv_timer_get_user_data(timer));
}

static void _root_primary_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    recorder_root_state_t *state = lv_event_get_user_data(event);
    recorder_service_snapshot_t snapshot;
    if (recorder_service_get_snapshot(&snapshot) != ESP_OK ||
            snapshot.operation_pending)
    {
        return;
    }
    if (snapshot.state == RECORDER_SERVICE_RECORDING ||
            snapshot.state == RECORDER_SERVICE_PAUSED)
    {
        state->local_error = recorder_service_stop();
    }
    else if (snapshot.state == RECORDER_SERVICE_PLAYING)
    {
        state->local_error = recorder_service_stop_playback();
    }
    else
    {
        /* Starting is the one command whose failure used to be invisible. */
        state->local_error = recorder_service_start();
    }
    _root_render(state);
}

static void _root_secondary_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    recorder_root_state_t *state = lv_event_get_user_data(event);
    recorder_service_snapshot_t snapshot;
    if (recorder_service_get_snapshot(&snapshot) != ESP_OK ||
            snapshot.operation_pending)
    {
        return;
    }
    if ((uint32_t)snapshot.state != state->last_state)
    {
        _root_render(state);
        return;
    }
    const esp_err_t result = snapshot.state == RECORDER_SERVICE_RECORDING ?
                             recorder_service_pause() :
                             snapshot.state == RECORDER_SERVICE_PAUSED ?
                             recorder_service_resume() : ESP_ERR_INVALID_STATE;
    state->local_error = result;
    _root_render(state);
}

static void _root_open_files(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    {
        app_ui_request_open_page(APP_MANAGER_ID_RECORDER, RECORDER_PAGE_FILES);
    }
}

static void _root_mount(const app_manager_page_context_t *context)
{
    recorder_root_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    state->last_state = UINT32_MAX;
    app_ui_page_create_task(&state->page, NULL, APP_UI_PAGE_FOCUS);
    app_ui_page_set_palette(&state->page, &recorder_palette);
    lv_obj_t *body = state->page.content;
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(body, 4, 0);

    state->status_label = app_ui_add_body_label(body, "就绪");
    lv_obj_set_style_text_align(state->status_label, LV_TEXT_ALIGN_CENTER, 0);
    state->duration_label = lv_label_create(body);
    lv_obj_set_width(state->duration_label, LV_PCT(100));
    lv_obj_set_style_text_align(state->duration_label, LV_TEXT_ALIGN_CENTER,
                                0);
    lv_obj_set_style_text_color(state->duration_label,
                                lv_color_hex(RECORDER_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(state->duration_label,
                               app_ui_font(APP_THEME_FONT_TITLE), 0);
    lv_label_set_text(state->duration_label, "0:00");

    state->progress = lv_bar_create(body);
    lv_obj_set_size(state->progress, LV_PCT(88), 7);
    lv_obj_set_style_bg_color(state->progress, lv_color_hex(RECORDER_COLOR_PRESSED), 0);
    lv_bar_set_range(state->progress, 0, 1000);
    app_ui_make_passive(state->progress, false);
    state->meta_label = app_ui_add_body_label(body, "--");
    lv_obj_set_style_text_align(state->meta_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(state->meta_label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->meta_label, lv_color_hex(RECORDER_COLOR_METADATA), 0);

    lv_obj_t *action = lv_obj_create(body);
    lv_obj_remove_style_all(action);
    lv_obj_set_size(action, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(action, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(action, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(action, 4, 0);
    app_ui_make_passive(action, false);
    lv_obj_t *action_row = app_ui_button_row_create(action, 100);
    lv_obj_set_flex_align(action_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(action_row, APP_UI_GAP_TIGHT, 0);
    state->record_button = app_ui_icon_button_create(action_row, APP_IMAGE_UI_RECORD,
        LV_SYMBOL_AUDIO, 100, APP_UI_BUTTON_SECONDARY, _root_primary_event, state);
    lv_obj_set_style_border_width(state->record_button, 4, 0);
    lv_obj_set_style_opa(state->record_button, LV_OPA_40, LV_STATE_DISABLED);
    state->pause_button = app_ui_icon_button_create(action_row, APP_IMAGE_UI_PAUSE,
        LV_SYMBOL_PAUSE, 64, APP_UI_BUTTON_SECONDARY, _root_secondary_event, state);
    lv_obj_set_style_bg_color(state->pause_button, lv_color_hex(RECORDER_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(state->pause_button, lv_color_hex(RECORDER_COLOR_PRESSED),
                              LV_STATE_PRESSED);
    state->primary_caption = lv_label_create(action);
    lv_obj_set_width(state->primary_caption, LV_PCT(100));
    lv_obj_set_height(state->primary_caption,
                      lv_font_get_line_height(app_ui_font(APP_THEME_FONT_SMALL)));
    lv_obj_set_style_text_align(state->primary_caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(state->primary_caption, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(state->primary_caption, lv_color_hex(RECORDER_COLOR_TEXT), 0);
    lv_label_set_text(state->primary_caption, "");
    app_ui_make_passive(state->primary_caption, false);

    lv_obj_t *library = app_ui_group_create(body);
    lv_obj_set_style_bg_color(library, lv_color_hex(RECORDER_COLOR_SURFACE), 0);
    (void)app_ui_group_add_entry(library, "播放库",
                                 &state->library_count_label,
                                 _root_open_files, NULL);
    lv_label_set_text(state->library_count_label, "正在读取");

    state->refresh_timer = app_ui_timer_create_passive(_root_refresh, 250U, state);
    _root_render(state);
}

static esp_err_t _root_pause(const app_manager_page_context_t *context)
{
    recorder_root_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _root_resume(const app_manager_page_context_t *context)
{
    recorder_root_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _root_render(state);
}

static void _root_unmount(const app_manager_page_context_t *context)
{
    recorder_root_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_recorder_root_ops =
{
    .mount = _root_mount,
    .resume = _root_resume,
    .pause = _root_pause,
    .unmount = _root_unmount,
};

const app_manager_page_definition_t recorder_root_page_definition =
{
    .ops = &s_recorder_root_ops,
    .memory_size = sizeof(recorder_root_state_t),
};

static const app_manager_page_route_t s_recorder_routes[] =
{
    {
        .page_id = "root",
        .definition = &recorder_root_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = RECORDER_PAGE_FILES,
        .definition = &recorder_files_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = RECORDER_PAGE_DETAIL,
        .definition = &recorder_detail_page_definition,
        .user_data = NULL,
    },
};

APP_MANAGER_APP_EXPORT_META_CARD(recorder, APP_IMAGE_RECORDER_ICON, "录音",
                                 APP_MANAGER_ID_RECORDER, "root",
                                 APP_MANAGER_APP_FLAG_NONE, s_recorder_routes,
                                 30U, "WAV 语音备忘",
                                 &recorder_control_center_card_ops);
