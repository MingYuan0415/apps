#define DBG_TAG "notes_editor"
#include "mt_log.h"

#include "notes_app_internal.h"

#include "app_manager.h"
#include "app_ui.h"
#include "app_ui_ime.h"
#include "lvgl.h"
#include "notes_job.h"
#include "notes_store.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NOTES_EDITOR_SAVE_DELAY_MS 600U
#define NOTES_EDITOR_POLL_PERIOD_MS 10U

typedef struct notes_editor_state
{
    app_ui_page_t page;
    app_ui_ime_t ime;
    lv_obj_t *textarea;
    lv_timer_t *save_timer;
    lv_timer_t *poll_timer;
    lv_obj_t *save_sheet;
    uint32_t id;
    uint32_t pending_intent_id;
    uint32_t load_request_id;
    uint32_t job_generation;
    uint32_t text_generation;
    notes_job_kind_t job_kind;
    uint8_t flags;
    esp_err_t last_error;
    bool mounted;
    bool resumed;
    bool loading;
    bool dirty;
    bool abandon_edits;
    bool ever_focused;
    bool session_initialized;
    bool intent_pending;
    bool load_pending;
    bool job_active;
} notes_editor_state_t;

_Static_assert(sizeof(notes_editor_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Notes editor state exceeds the lifecycle arena slot");

static esp_err_t _notes_editor_apply_id_sync(notes_editor_state_t *state,
        uint32_t note_id);
static esp_err_t _notes_editor_request_apply_id(notes_editor_state_t *state,
        uint32_t note_id);
static esp_err_t _notes_editor_drain_job(notes_editor_state_t *state,
        bool reschedule);
static void _notes_editor_apply_job_result(notes_editor_state_t *state,
        const notes_job_result_t *result, bool reschedule);
static void _notes_editor_dismiss_save_sheet(notes_editor_state_t *state);
static void _notes_editor_start_poll(notes_editor_state_t *state);
static void _notes_editor_schedule_save(notes_editor_state_t *state,
                                        uint32_t delay_ms);

static void _notes_editor_set_status(notes_editor_state_t *state,
                                     const char *text)
{
    if (state->page.root != NULL && text != NULL)
    {
        app_ui_page_set_subtitle(&state->page, text);
    }
}

static void _notes_editor_set_title(notes_editor_state_t *state,
                                    const char *text)
{
    if (state->page.root != NULL && text != NULL)
    {
        app_ui_page_set_title(&state->page, text);
    }
}

static void _notes_editor_start_poll(notes_editor_state_t *state)
{
    if (state == NULL || state->poll_timer == NULL || !state->resumed ||
            !state->job_active)
    {
        return;
    }
    lv_timer_reset(state->poll_timer);
    lv_timer_resume(state->poll_timer);
}

static void _notes_editor_schedule_save(notes_editor_state_t *state,
                                        uint32_t delay_ms)
{
    if (state == NULL || state->save_timer == NULL || !state->resumed ||
            !state->dirty || state->load_pending || state->job_active)
    {
        return;
    }
    lv_timer_set_period(state->save_timer, delay_ms);
    lv_timer_reset(state->save_timer);
    lv_timer_resume(state->save_timer);
}

static void _notes_editor_dismiss_save_sheet(notes_editor_state_t *state)
{
    if (state != NULL && state->save_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->save_sheet);
        state->save_sheet = NULL;
    }
}

static esp_err_t _notes_editor_apply_id_sync(notes_editor_state_t *state,
        uint32_t note_id)
{
    if (state == NULL || !state->mounted || state->textarea == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    const notes_record_t *record = note_id != 0U ?
                                   notes_store_find(note_id) : NULL;
    state->loading = true;
    lv_obj_remove_state(state->textarea, LV_STATE_DISABLED);
    if (record != NULL)
    {
        state->id = record->id;
        state->flags = record->flags;
        lv_textarea_set_text(state->textarea, record->text);
        _notes_editor_set_title(state, "编辑备忘录");
        _notes_editor_set_status(state, "已保存");
    }
    else
    {
        state->id = 0U;
        state->flags = 0U;
        lv_textarea_set_text(state->textarea, "");
        _notes_editor_set_title(state, "新建备忘录");
        _notes_editor_set_status(state, "新备忘录");
    }
    lv_textarea_set_cursor_pos(state->textarea, LV_TEXTAREA_CURSOR_LAST);
    state->loading = false;
    state->load_pending = false;
    state->last_error = ESP_OK;
    state->dirty = false;
    state->abandon_edits = false;
    state->ever_focused = false;
    state->text_generation = 0U;
    state->job_generation = 0U;
    if (state->save_timer != NULL)
    {
        lv_timer_pause(state->save_timer);
    }
    return ESP_OK;
}

static void _notes_editor_apply_job_result(notes_editor_state_t *state,
        const notes_job_result_t *result, bool reschedule)
{
    if (state == NULL || result == NULL)
    {
        return;
    }
    switch (result->kind)
    {
    case NOTES_JOB_KIND_LOAD:
        state->loading = false;
        if (result->status == ESP_OK)
        {
            state->last_error = ESP_OK;
            (void)_notes_editor_apply_id_sync(state, state->load_request_id);
            _notes_editor_dismiss_save_sheet(state);
        }
        else
        {
            state->last_error = result->status;
            state->loading = true;
            if (state->load_request_id != 0U)
            {
                state->id = state->load_request_id;
                state->flags = 0U;
                state->load_pending = true;
                lv_textarea_set_text(state->textarea, "");
                lv_obj_add_state(state->textarea, LV_STATE_DISABLED);
                _notes_editor_set_title(state, "编辑备忘录");
                _notes_editor_set_status(state, "保存失败");
            }
            else
            {
                state->id = 0U;
                state->flags = 0U;
                state->load_pending = false;
                lv_textarea_set_text(state->textarea, "");
                lv_obj_remove_state(state->textarea, LV_STATE_DISABLED);
                _notes_editor_set_title(state, "新建备忘录");
                _notes_editor_set_status(state, "新备忘录");
            }
            lv_textarea_set_cursor_pos(state->textarea,
                                       LV_TEXTAREA_CURSOR_LAST);
            state->loading = false;
            state->dirty = false;
            state->abandon_edits = false;
            state->ever_focused = false;
            state->text_generation = 0U;
            state->job_generation = 0U;
            if (state->save_timer != NULL)
            {
                lv_timer_pause(state->save_timer);
            }
        }
        break;
    case NOTES_JOB_KIND_CREATE:
    case NOTES_JOB_KIND_UPDATE:
        state->last_error = result->status;
        if (result->status == ESP_OK)
        {
            if (result->kind == NOTES_JOB_KIND_CREATE)
            {
                state->id = result->created_id;
            }
            _notes_editor_set_title(state, "编辑备忘录");
            const char *text = lv_textarea_get_text(state->textarea);
            const bool empty = text == NULL || text[0] == '\0';
            if (!empty && state->text_generation == state->job_generation)
            {
                state->dirty = false;
                _notes_editor_set_status(state, "已保存");
            }
            else
            {
                state->dirty = true;
                _notes_editor_set_status(state, "未保存");
                if (reschedule && !empty)
                {
                    _notes_editor_schedule_save(state,
                                                NOTES_EDITOR_SAVE_DELAY_MS);
                }
            }
        }
        else
        {
            state->dirty = true;
            _notes_editor_set_status(state, "保存失败");
        }
        break;
    case NOTES_JOB_KIND_DELETE:
        state->last_error = result->status;
        if (result->status == ESP_OK)
        {
            state->id = 0U;
            state->flags = 0U;
            state->dirty = false;
            state->text_generation = 0U;
            _notes_editor_set_title(state, "新建备忘录");
            _notes_editor_set_status(state, "新备忘录");
        }
        else
        {
            state->dirty = true;
            _notes_editor_set_status(state, "保存失败");
        }
        break;
    default:
        break;
    }
}

static esp_err_t _notes_editor_drain_job(notes_editor_state_t *state,
        bool reschedule)
{
    if (state == NULL || !state->job_active)
    {
        return ESP_OK;
    }
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    notes_job_result_t result;
    const esp_err_t wait = notes_job_wait(&result);
    state->job_active = false;
    if (wait != ESP_OK)
    {
        state->dirty = true;
        _notes_editor_set_status(state, "保存失败");
        return wait;
    }
    _notes_editor_apply_job_result(state, &result, reschedule);
    return ESP_OK;
}

static void _notes_editor_poll_timer_callback(lv_timer_t *timer)
{
    notes_editor_state_t *state = lv_timer_get_user_data(timer);
    if (state == NULL || !state->mounted || !state->job_active)
    {
        lv_timer_pause(timer);
        return;
    }
    notes_job_result_t result;
    const esp_err_t poll = notes_job_poll(&result);
    if (poll == ESP_ERR_NOT_FINISHED)
    {
        return;
    }
    lv_timer_pause(timer);
    state->job_active = false;
    if (poll == ESP_OK)
    {
        _notes_editor_apply_job_result(state, &result, state->resumed);
    }
}

static void _notes_editor_save_timer_callback(lv_timer_t *timer)
{
    notes_editor_state_t *state = lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    if (state == NULL || !state->mounted || state->textarea == NULL ||
            state->load_pending || state->job_active)
    {
        return;
    }
    const char *text = lv_textarea_get_text(state->textarea);
    if (text == NULL || text[0] == '\0')
    {
        if (state->id != 0U)
        {
            state->dirty = true;
            _notes_editor_set_status(state, "未保存");
        }
        else
        {
            state->dirty = false;
            _notes_editor_set_status(state, "新备忘录");
        }
        return;
    }
    if (!state->dirty)
    {
        return;
    }
    esp_err_t result;
    notes_job_kind_t kind;
    if (state->id == 0U)
    {
        result = notes_job_submit_create(text, state->flags);
        kind = NOTES_JOB_KIND_CREATE;
    }
    else
    {
        result = notes_job_submit_update(state->id, text, state->flags);
        kind = NOTES_JOB_KIND_UPDATE;
    }
    if (result != ESP_OK)
    {
        state->dirty = true;
        _notes_editor_set_status(state, "保存失败");
        return;
    }
    state->job_active = true;
    state->job_kind = kind;
    state->job_generation = state->text_generation;
    _notes_editor_start_poll(state);
}

static esp_err_t _notes_editor_request_apply_id(notes_editor_state_t *state,
        uint32_t note_id)
{
    if (state == NULL || !state->mounted || state->textarea == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (state->job_active)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (!notes_store_is_initialized())
    {
        const esp_err_t submit = notes_job_submit_load();
        state->load_request_id = note_id;
        if (submit != ESP_OK)
        {
            state->last_error = submit;
            state->loading = true;
            if (note_id != 0U)
            {
                state->id = note_id;
                state->flags = 0U;
                state->load_pending = true;
                lv_textarea_set_text(state->textarea, "");
                lv_obj_add_state(state->textarea, LV_STATE_DISABLED);
                _notes_editor_set_title(state, "编辑备忘录");
                _notes_editor_set_status(state, "保存失败");
            }
            else
            {
                state->id = 0U;
                state->flags = 0U;
                state->load_pending = false;
                lv_textarea_set_text(state->textarea, "");
                lv_obj_remove_state(state->textarea, LV_STATE_DISABLED);
                _notes_editor_set_title(state, "新建备忘录");
                _notes_editor_set_status(state, "新备忘录");
            }
            lv_textarea_set_cursor_pos(state->textarea,
                                       LV_TEXTAREA_CURSOR_LAST);
            state->loading = false;
            state->dirty = false;
            state->abandon_edits = false;
            state->ever_focused = false;
            state->text_generation = 0U;
            state->job_generation = 0U;
            if (state->save_timer != NULL)
            {
                lv_timer_pause(state->save_timer);
            }
            return submit;
        }
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_LOAD;
        state->last_error = ESP_OK;
        state->loading = true;
        lv_textarea_set_text(state->textarea, "");
        lv_obj_add_state(state->textarea, LV_STATE_DISABLED);
        _notes_editor_set_title(state, note_id != 0U ?
                                "编辑备忘录" : "新建备忘录");
        _notes_editor_set_status(state, "加载中…");
        lv_textarea_set_cursor_pos(state->textarea,
                                   LV_TEXTAREA_CURSOR_LAST);
        state->loading = false;
        state->dirty = false;
        state->abandon_edits = false;
        state->ever_focused = false;
        state->load_pending = false;
        state->text_generation = 0U;
        state->job_generation = 0U;
        if (state->save_timer != NULL)
        {
            lv_timer_pause(state->save_timer);
        }
        _notes_editor_start_poll(state);
        return ESP_OK;
    }
    return _notes_editor_apply_id_sync(state, note_id);
}

static esp_err_t _notes_editor_leave(notes_editor_state_t *state)
{
    if (state == NULL || !state->mounted || state->textarea == NULL)
    {
        return ESP_OK;
    }
    if (state->job_active)
    {
        const esp_err_t drain = _notes_editor_drain_job(state, false);
        if (drain != ESP_OK)
        {
            return drain;
        }
    }
    if (state->load_pending)
    {
        const esp_err_t request = _notes_editor_request_apply_id(state,
            state->id);
        if (request != ESP_OK)
        {
            state->dirty = true;
            _notes_editor_set_status(state, "保存失败");
            return request;
        }
        if (state->job_active)
        {
            const esp_err_t drain = _notes_editor_drain_job(state, false);
            if (drain != ESP_OK)
            {
                return drain;
            }
        }
        if (state->load_pending)
        {
            state->dirty = true;
            _notes_editor_set_status(state, "保存失败");
            return state->last_error != ESP_OK ?
                   state->last_error : ESP_FAIL;
        }
    }
    const char *text = lv_textarea_get_text(state->textarea);
    if (text == NULL)
    {
        text = "";
    }
    if (text[0] == '\0')
    {
        if (state->id != 0U)
        {
            const esp_err_t submit = notes_job_submit_delete(state->id);
            if (submit != ESP_OK)
            {
                state->dirty = true;
                _notes_editor_set_status(state, "保存失败");
                return submit;
            }
            state->job_active = true;
            state->job_kind = NOTES_JOB_KIND_DELETE;
            if (state->poll_timer != NULL)
            {
                lv_timer_pause(state->poll_timer);
            }
            notes_job_result_t result;
            const esp_err_t wait = notes_job_wait(&result);
            state->job_active = false;
            if (wait != ESP_OK)
            {
                state->dirty = true;
                _notes_editor_set_status(state, "保存失败");
                return wait;
            }
            _notes_editor_apply_job_result(state, &result, false);
            if (result.status != ESP_OK)
            {
                return result.status;
            }
        }
        state->dirty = false;
        return ESP_OK;
    }
    if (!state->dirty)
    {
        return ESP_OK;
    }
    const notes_job_kind_t kind = state->id == 0U ?
                                  NOTES_JOB_KIND_CREATE :
                                  NOTES_JOB_KIND_UPDATE;
    const esp_err_t submit = kind == NOTES_JOB_KIND_CREATE ?
                             notes_job_submit_create(text, state->flags) :
                             notes_job_submit_update(state->id, text,
                                 state->flags);
    if (submit != ESP_OK)
    {
        state->dirty = true;
        _notes_editor_set_status(state, "保存失败");
        return submit;
    }
    state->job_active = true;
    state->job_kind = kind;
    state->job_generation = state->text_generation;
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    notes_job_result_t result;
    const esp_err_t wait = notes_job_wait(&result);
    state->job_active = false;
    if (wait != ESP_OK)
    {
        state->dirty = true;
        _notes_editor_set_status(state, "保存失败");
        return wait;
    }
    _notes_editor_apply_job_result(state, &result, false);
    return result.status;
}

static void _notes_editor_text_event(lv_event_t *event)
{
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_READY)
    {
        app_ui_ime_hide(&state->ime);
        return;
    }
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED)
    {
        state->ever_focused = true;
        return;
    }
    if (code != LV_EVENT_VALUE_CHANGED || state->loading ||
            !state->mounted)
    {
        return;
    }
    ++state->text_generation;
    state->dirty = true;
    state->abandon_edits = false;
    _notes_editor_set_status(state, "未保存");
    if (state->save_timer != NULL && state->resumed)
    {
        lv_timer_set_period(state->save_timer, NOTES_EDITOR_SAVE_DELAY_MS);
        lv_timer_reset(state->save_timer);
        lv_timer_resume(state->save_timer);
    }
}

static void _notes_editor_newline_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->mounted || state->textarea == NULL)
    {
        return;
    }
    if (!app_ui_ime_commit(&state->ime))
    {
        return;
    }
    if (!state->ever_focused)
    {
        lv_textarea_set_cursor_pos(state->textarea,
                                   LV_TEXTAREA_CURSOR_LAST);
    }
    lv_textarea_add_text(state->textarea, "\n");
}

static void _notes_editor_retry_event(lv_event_t *event);
static void _notes_editor_discard_event(lv_event_t *event);

static void _notes_editor_show_save_failure(notes_editor_state_t *state)
{
    if (state == NULL || state->save_sheet != NULL || !state->mounted ||
            state->page.root == NULL)
    {
        return;
    }
    state->save_sheet = app_ui_sheet_open(state->page.root, "保存失败",
                                          "无法写入备忘录存储");
    if (state->save_sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->save_sheet, "重试", false,
                                  _notes_editor_retry_event, state);
    (void)app_ui_sheet_add_action(state->save_sheet, "放弃并返回", true,
                                  _notes_editor_discard_event, state);
}

static void _notes_editor_retry_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->mounted || state->save_sheet == NULL)
    {
        return;
    }
    if (state->load_pending)
    {
        if (state->job_active)
        {
            return;
        }
        if (_notes_editor_request_apply_id(state, state->id) == ESP_OK &&
                !state->job_active)
        {
            _notes_editor_dismiss_save_sheet(state);
        }
        return;
    }
    if (_notes_editor_leave(state) == ESP_OK)
    {
        _notes_editor_dismiss_save_sheet(state);
    }
}

static void _notes_editor_discard_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->mounted)
    {
        return;
    }
    state->abandon_edits = true;
    _notes_editor_dismiss_save_sheet(state);
    app_ui_request_back();
}

static void _notes_editor_new_intent(
    const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    notes_editor_arg_t argument = {.note_id = 0U};
    if (!notes_editor_arg_read(context->arguments, &argument))
    {
        argument.note_id = 0U;
    }
    if (!state->mounted || state->textarea == NULL)
    {
        state->pending_intent_id = argument.note_id;
        state->intent_pending = true;
        return;
    }
    if (state->save_timer != NULL)
    {
        lv_timer_pause(state->save_timer);
    }
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    app_ui_ime_hide(&state->ime);
    if (!state->abandon_edits &&
            _notes_editor_leave(state) != ESP_OK)
    {
        if (state->page.root != NULL)
        {
            (void)app_ui_toast_show(state->page.root, "保存失败");
        }
        return;
    }
    if (state->abandon_edits && state->job_active)
    {
        (void)_notes_editor_drain_job(state, false);
    }
    _notes_editor_dismiss_save_sheet(state);
    state->session_initialized = true;
    (void)_notes_editor_request_apply_id(state, argument.note_id);
}

static void _notes_editor_mount(const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    state->mounted = false;
    state->resumed = false;
    state->textarea = NULL;
    state->save_timer = NULL;
    state->poll_timer = NULL;
    state->save_sheet = NULL;
    state->job_active = false;
    state->loading = false;
    app_ui_page_create(&state->page, "新建备忘录", true);
    if (state->page.root == NULL)
    {
        return;
    }
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_NONE);
    lv_obj_set_scrollable(state->page.content, false);
    lv_obj_set_style_pad_top(state->page.content, 8, 0);
    lv_obj_set_style_pad_bottom(state->page.content, 24, 0);

    if (app_ui_ime_create(&state->page, &state->ime) != ESP_OK)
    {
        LOG_E("notes editor IME allocation failed");
        return;
    }
    const app_ui_ime_textarea_config_t config =
    {
        .placeholder = "写点什么呢…",
        .initial_text = NULL,
        .max_length = 0U,
        .max_bytes = NOTES_TEXT_MAX_BYTES,
        .password = false,
        .allow_chinese = true,
        .default_language = APP_UI_IME_LANGUAGE_ZH,
        .multiline = true,
    };
    state->textarea = app_ui_ime_add_textarea(&state->ime,
        state->page.content,
        &config);
    if (state->textarea == NULL)
    {
        LOG_E("notes editor textarea allocation failed");
        app_ui_ime_destroy(&state->ime);
        return;
    }
    lv_obj_set_width(state->textarea, LV_PCT(100));
    lv_obj_set_height(state->textarea, 0);
    lv_obj_set_flex_grow(state->textarea, 1);
    lv_obj_set_scroll_dir(state->textarea, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(state->textarea, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(state->textarea, _notes_editor_text_event,
                        LV_EVENT_ALL, state);
    (void)app_ui_page_set_action(&state->page, 0U, LV_SYMBOL_NEW_LINE,
                                 _notes_editor_newline_event, state);

    state->save_timer = app_ui_timer_create_passive(
                            _notes_editor_save_timer_callback,
                            NOTES_EDITOR_SAVE_DELAY_MS, state);
    state->poll_timer = app_ui_timer_create_passive(
                            _notes_editor_poll_timer_callback,
                            NOTES_EDITOR_POLL_PERIOD_MS, state);
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    state->mounted = true;
    uint32_t note_id = 0U;
    if (state->intent_pending)
    {
        note_id = state->pending_intent_id;
        state->pending_intent_id = 0U;
        state->intent_pending = false;
    }
    else if (!state->session_initialized)
    {
        notes_editor_arg_t argument = {.note_id = 0U};
        if (notes_editor_arg_read(context->arguments, &argument))
        {
            note_id = argument.note_id;
        }
    }
    else
    {
        note_id = state->id;
    }
    state->session_initialized = true;
    (void)_notes_editor_request_apply_id(state, note_id);
}

static void _notes_editor_resume(const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    state->resumed = true;
    if (state->job_active)
    {
        _notes_editor_start_poll(state);
        return;
    }
    if (state->dirty && state->textarea != NULL &&
            state->save_timer != NULL)
    {
        const char *text = lv_textarea_get_text(state->textarea);
        if (text != NULL && text[0] != '\0')
        {
            _notes_editor_schedule_save(state, NOTES_EDITOR_SAVE_DELAY_MS);
        }
    }
}

static esp_err_t _notes_editor_pause(
    const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    state->resumed = false;
    if (state->save_timer != NULL)
    {
        lv_timer_pause(state->save_timer);
    }
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    app_ui_ime_hide(&state->ime);
    if (state->abandon_edits || !state->mounted ||
            state->textarea == NULL)
    {
        return ESP_OK;
    }
    const esp_err_t result = _notes_editor_leave(state);
    if (result != ESP_OK)
    {
        state->resumed = true;
        _notes_editor_show_save_failure(state);
    }
    return result;
}

static void _notes_editor_unmount(const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    state->mounted = false;
    state->resumed = false;
    if (state->save_timer != NULL)
    {
        lv_timer_delete(state->save_timer);
        state->save_timer = NULL;
    }
    if (state->poll_timer != NULL)
    {
        lv_timer_delete(state->poll_timer);
        state->poll_timer = NULL;
    }
    if (state->job_active)
    {
        notes_job_result_t result;
        (void)notes_job_wait(&result);
        state->job_active = false;
    }
    _notes_editor_dismiss_save_sheet(state);
    app_ui_ime_destroy(&state->ime);
    app_ui_page_destroy(&state->page);
    state->textarea = NULL;
    state->loading = false;
    state->dirty = false;
    state->abandon_edits = false;
    state->ever_focused = false;
    state->load_pending = false;
}

static const app_manager_page_ops_t s_notes_editor_ops =
{
    .mount = _notes_editor_mount,
    .new_intent = _notes_editor_new_intent,
    .resume = _notes_editor_resume,
    .pause = _notes_editor_pause,
    .unmount = _notes_editor_unmount,
};

const app_manager_page_definition_t notes_editor_page_definition =
{
    .ops = &s_notes_editor_ops,
    .memory_size = sizeof(notes_editor_state_t),
};
