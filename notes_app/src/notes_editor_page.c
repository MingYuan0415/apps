#define DBG_TAG "notes_editor"
#include "mt_log.h"

#include "notes_app_internal.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_ui.h"
#include "app_ui_ime.h"
#include "app_ui_theme.h"
#include "lvgl.h"
#include "notes_job.h"
#include "notes_store.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NOTES_EDITOR_SAVE_DELAY_MS 600U
#define NOTES_EDITOR_POLL_PERIOD_MS 20U
#define NOTES_EDITOR_LIMIT_TEXT "已达到长度上限"

typedef enum notes_editor_failure_kind
{
    NOTES_EDITOR_FAILURE_NONE = 0,
    NOTES_EDITOR_FAILURE_LOAD,
    NOTES_EDITOR_FAILURE_SAVE,
    NOTES_EDITOR_FAILURE_DELETE,
} notes_editor_failure_kind_t;

typedef struct notes_editor_state
{
    app_ui_page_t page;
    app_ui_ime_t ime;
    lv_obj_t *textarea;
    lv_obj_t *keyboard_action;
    bool keyboard_open;
    lv_timer_t *save_timer;
    lv_timer_t *poll_timer;
    lv_obj_t *failure_sheet;
    lv_obj_t *delete_sheet;
    char *retained_text;
    uint32_t id;
    notes_editor_arg_t pending_intent;
    notes_editor_arg_t load_request;
    uint32_t job_generation;
    uint32_t text_generation;
    notes_job_kind_t job_kind;
    notes_editor_failure_kind_t failure_kind;
    uint8_t flags;
    esp_err_t last_error;
    bool mounted;
    bool resumed;
    bool syncing_text;
    bool dirty;
    bool abandon_edits;
    bool session_initialized;
    bool intent_pending;
    bool intent_after_delete;
    bool load_pending;
    bool load_failed;
    bool job_active;
    bool delete_confirmed;
} notes_editor_state_t;

_Static_assert(sizeof(notes_editor_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Notes editor state exceeds the lifecycle arena slot");

static esp_err_t _notes_editor_apply_record(notes_editor_state_t *state,
        notes_editor_arg_t argument);
static esp_err_t _notes_editor_open(notes_editor_state_t *state,
                                    notes_editor_arg_t argument);
static esp_err_t _notes_editor_drain_job(notes_editor_state_t *state,
        bool reschedule);
static void _notes_editor_apply_job_result(notes_editor_state_t *state,
        const notes_job_result_t *result, bool reschedule);
static void _notes_editor_dismiss_failure_sheet(notes_editor_state_t *state);
static void _notes_editor_dismiss_delete_sheet(notes_editor_state_t *state);
static void _notes_editor_start_poll(notes_editor_state_t *state);
static void _notes_editor_schedule_save(notes_editor_state_t *state,
                                        uint32_t delay_ms);
static esp_err_t _notes_editor_leave(notes_editor_state_t *state,
                                     bool allow_empty_delete,
                                     bool *empty_confirm_out);
static void _notes_editor_show_failure(notes_editor_state_t *state,
                                       notes_editor_failure_kind_t kind);
static void _notes_editor_enter_load_failure(notes_editor_state_t *state,
        esp_err_t error);
static bool _notes_editor_text_blank(const lv_obj_t *textarea);
static void _notes_editor_insert_newline(notes_editor_state_t *state);

static void _notes_editor_set_status(notes_editor_state_t *state,
                                     const char *text,
                                     app_ui_status_t status)
{
    if (state->page.root != NULL && text != NULL)
    {
        app_ui_page_set_subtitle(&state->page, text);
        if (state->page.subtitle != NULL)
        {
            app_ui_set_status_text(state->page.subtitle, text, status);
        }
    }
}

static void _notes_editor_update_mode(notes_editor_state_t *state)
{
    if (state->textarea == NULL)
    {
        return;
    }
    const bool editing = state->ime.visible;
    if (state->keyboard_action != NULL && state->keyboard_open != editing)
    {
        state->keyboard_open = editing;
        app_ui_icon_button_set(state->keyboard_action, editing ? APP_IMAGE_UI_CHECK : APP_IMAGE_UI_EDIT,
                               editing ? LV_SYMBOL_OK : LV_SYMBOL_EDIT, APP_UI_BUTTON_PRIMARY);
    }
    lv_obj_set_style_border_width(state->textarea, editing ? 2 : 0, LV_PART_CURSOR);
    lv_obj_set_style_pad_bottom(state->page.content, editing ? APP_UI_GAP_TIGHT : 24, 0);
    if (!editing)
    {
        app_ui_apply_safe_padding(state->page.content, false, false, true);
    }
}

static void _notes_editor_present(notes_editor_state_t *state)
{
    const bool todo = (state->flags & NOTES_FLAG_TODO) != 0U;
    const bool done = (state->flags & NOTES_FLAG_DONE) != 0U;
    app_ui_page_set_title(&state->page, done ? "已完成" : todo ? "待办" : "笔记");
    lv_textarea_set_placeholder_text(state->textarea, todo ? "要做什么？" : "记下你的想法…");
    lv_textarea_set_cursor_pos(state->textarea, 0);
    if (state->id == 0U && state->resumed)
    {
        app_ui_ime_show_for(&state->ime, state->textarea);
    }
    _notes_editor_update_mode(state);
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
            !state->dirty || state->load_pending || state->load_failed ||
            state->job_active)
    {
        return;
    }
    lv_timer_set_period(state->save_timer, delay_ms);
    lv_timer_reset(state->save_timer);
    lv_timer_resume(state->save_timer);
}

static void _notes_editor_dismiss_failure_sheet(notes_editor_state_t *state)
{
    if (state != NULL && state->failure_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->failure_sheet);
        state->failure_sheet = NULL;
    }
}

static void _notes_editor_dismiss_delete_sheet(notes_editor_state_t *state)
{
    if (state != NULL && state->delete_sheet != NULL)
    {
        app_ui_sheet_dismiss(state->delete_sheet);
        state->delete_sheet = NULL;
    }
}

static bool _notes_editor_text_blank(const lv_obj_t *textarea)
{
    return textarea == NULL ||
           notes_text_is_blank(lv_textarea_get_text(textarea));
}

static void _notes_editor_enter_load_failure(notes_editor_state_t *state,
        esp_err_t error)
{
    state->last_error = error;
    state->load_failed = true;
    state->id = state->load_request.note_id;
    state->flags = 0U;
    state->load_pending = state->load_request.note_id != 0U;
    state->syncing_text = true;
    if (state->textarea != NULL)
    {
        lv_textarea_set_text(state->textarea, "");
        lv_obj_add_state(state->textarea, LV_STATE_DISABLED);
        lv_textarea_set_cursor_pos(state->textarea,
                                   LV_TEXTAREA_CURSOR_LAST);
    }
    state->syncing_text = false;
    state->dirty = false;
    state->delete_confirmed = false;
    state->abandon_edits = false;
    state->intent_after_delete = false;
    state->text_generation = 0U;
    state->job_generation = 0U;
    if (state->save_timer != NULL)
    {
        lv_timer_pause(state->save_timer);
    }
    app_ui_page_set_title(&state->page, "备忘录");
    _notes_editor_set_status(state, "加载失败", APP_UI_STATUS_ERROR);
    _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_LOAD);
}

static esp_err_t _notes_editor_apply_record(notes_editor_state_t *state,
        notes_editor_arg_t argument)
{
    if (state == NULL || !state->mounted || state->textarea == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    const uint32_t note_id = argument.note_id;
    const notes_record_t *record = note_id != 0U ?
                                   notes_store_find(note_id) : NULL;
    const bool missing = note_id != 0U && record == NULL;
    state->syncing_text = true;
    lv_obj_remove_state(state->textarea, LV_STATE_DISABLED);
    if (record != NULL)
    {
        state->id = record->id;
        state->flags = record->flags;
        lv_textarea_set_text(state->textarea, record->text);
        _notes_editor_set_status(state, "已保存", APP_UI_STATUS_SUCCESS);
    }
    else
    {
        state->id = 0U;
        state->flags = argument.draft_flags & NOTES_FLAG_TODO;
        lv_textarea_set_text(state->textarea, "");
        _notes_editor_set_status(state, "空白草稿", APP_UI_STATUS_NEUTRAL);
    }
    _notes_editor_present(state);
    state->syncing_text = false;
    state->load_pending = false;
    state->load_failed = false;
    state->last_error = missing ? ESP_ERR_NOT_FOUND : ESP_OK;
    state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
    state->dirty = false;
    state->delete_confirmed = false;
    state->abandon_edits = false;
    state->intent_after_delete = false;
    state->text_generation = 0U;
    state->job_generation = 0U;
    if (state->save_timer != NULL)
    {
        lv_timer_pause(state->save_timer);
    }
    if (missing && state->page.root != NULL)
    {
        (void)app_ui_toast_show(state->page.root, "备忘录不存在");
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
        state->syncing_text = false;
        if (result->status == ESP_OK)
        {
            state->last_error = ESP_OK;
            state->load_failed = false;
            if (state->failure_kind == NOTES_EDITOR_FAILURE_LOAD)
            {
                _notes_editor_dismiss_failure_sheet(state);
            }
            (void)_notes_editor_apply_record(state, state->load_request);
        }
        else
        {
            _notes_editor_enter_load_failure(state, result->status);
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
            const bool empty = _notes_editor_text_blank(state->textarea);
            if (!empty && state->text_generation == state->job_generation)
            {
                state->dirty = false;
                _notes_editor_set_status(state, "已保存",
                                         APP_UI_STATUS_SUCCESS);
            }
            else
            {
                state->dirty = true;
                _notes_editor_set_status(state, "编辑中…",
                                         APP_UI_STATUS_NEUTRAL);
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
            _notes_editor_set_status(state, "保存失败", APP_UI_STATUS_ERROR);
            _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_SAVE);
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
            state->delete_confirmed = false;
            state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
            _notes_editor_present(state);
            _notes_editor_set_status(state, "空白草稿",
                                     APP_UI_STATUS_NEUTRAL);
        }
        else
        {
            state->dirty = true;
            _notes_editor_set_status(state, "删除失败", APP_UI_STATUS_ERROR);
            _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_DELETE);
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
        const notes_editor_failure_kind_t kind =
            state->job_kind == NOTES_JOB_KIND_DELETE ?
            NOTES_EDITOR_FAILURE_DELETE : NOTES_EDITOR_FAILURE_SAVE;
        _notes_editor_set_status(state,
                                 kind == NOTES_EDITOR_FAILURE_DELETE ? "删除失败" : "保存失败",
                                 APP_UI_STATUS_ERROR);
        _notes_editor_show_failure(state, kind);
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
            state->load_pending || state->load_failed || state->job_active)
    {
        return;
    }
    const char *text = lv_textarea_get_text(state->textarea);
    if (notes_text_is_blank(text))
    {
        if (state->id != 0U)
        {
            state->dirty = true;
            _notes_editor_set_status(state, "编辑中…", APP_UI_STATUS_NEUTRAL);
        }
        else
        {
            state->dirty = false;
            _notes_editor_set_status(state, "空白草稿",
                                     APP_UI_STATUS_NEUTRAL);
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
        _notes_editor_set_status(state, "保存失败", APP_UI_STATUS_ERROR);
        _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_SAVE);
        return;
    }
    state->job_active = true;
    state->job_kind = kind;
    state->job_generation = state->text_generation;
    state->delete_confirmed = false;
    _notes_editor_set_status(state, "保存中…", APP_UI_STATUS_ACCENT);
    _notes_editor_start_poll(state);
}

static esp_err_t _notes_editor_open(notes_editor_state_t *state,
                                    notes_editor_arg_t argument)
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
        state->load_request = argument;
        state->load_failed = false;
        state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
        const esp_err_t submit = notes_job_submit_load();
        if (submit != ESP_OK)
        {
            _notes_editor_enter_load_failure(state, submit);
            return submit;
        }
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_LOAD;
        state->last_error = ESP_OK;
        state->syncing_text = true;
        lv_textarea_set_text(state->textarea, "");
        lv_obj_add_state(state->textarea, LV_STATE_DISABLED);
        app_ui_page_set_title(&state->page, "备忘录");
        _notes_editor_set_status(state, "加载中…", APP_UI_STATUS_ACCENT);
        lv_textarea_set_cursor_pos(state->textarea,
                                   LV_TEXTAREA_CURSOR_LAST);
        state->syncing_text = false;
        state->dirty = false;
        state->abandon_edits = false;
        state->intent_after_delete = false;
        state->load_pending = false;
        state->text_generation = 0U;
        state->job_generation = 0U;
        state->delete_confirmed = false;
        if (state->save_timer != NULL)
        {
            lv_timer_pause(state->save_timer);
        }
        _notes_editor_start_poll(state);
        return ESP_OK;
    }
    return _notes_editor_apply_record(state, argument);
}

static esp_err_t _notes_editor_leave(notes_editor_state_t *state,
                                     bool allow_empty_delete,
                                     bool *empty_confirm_out)
{
    if (empty_confirm_out != NULL)
    {
        *empty_confirm_out = false;
    }
    if (state == NULL || !state->mounted || state->textarea == NULL)
    {
        return ESP_OK;
    }
    if (state->load_failed)
    {
        _notes_editor_set_status(state, "加载失败", APP_UI_STATUS_ERROR);
        _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_LOAD);
        return state->last_error;
    }
    if (state->job_active)
    {
        const esp_err_t drain = _notes_editor_drain_job(state, false);
        if (drain != ESP_OK)
        {
            return drain;
        }
    }
    const char *text = lv_textarea_get_text(state->textarea);
    if (notes_text_is_blank(text))
    {
        if (state->id != 0U)
        {
            if (!allow_empty_delete)
            {
                if (empty_confirm_out != NULL)
                {
                    *empty_confirm_out = true;
                }
                state->dirty = true;
                _notes_editor_set_status(state, "编辑中…",
                                         APP_UI_STATUS_NEUTRAL);
                return ESP_OK;
            }
            const esp_err_t submit = notes_job_submit_delete(state->id);
            if (submit != ESP_OK)
            {
                state->dirty = true;
                _notes_editor_set_status(state, "删除失败",
                                         APP_UI_STATUS_ERROR);
                _notes_editor_show_failure(state,
                                           NOTES_EDITOR_FAILURE_DELETE);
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
                _notes_editor_set_status(state, "删除失败",
                                         APP_UI_STATUS_ERROR);
                _notes_editor_show_failure(state,
                                           NOTES_EDITOR_FAILURE_DELETE);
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
        _notes_editor_set_status(state, "保存失败", APP_UI_STATUS_ERROR);
        _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_SAVE);
        return submit;
    }
    state->job_active = true;
    state->job_kind = kind;
    state->job_generation = state->text_generation;
    _notes_editor_set_status(state, "保存中…", APP_UI_STATUS_ACCENT);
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
        _notes_editor_set_status(state, "保存失败", APP_UI_STATUS_ERROR);
        _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_SAVE);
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
        _notes_editor_insert_newline(state);
        return;
    }
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED || code == LV_EVENT_CANCEL)
    {
        _notes_editor_update_mode(state);
        return;
    }
    if (code != LV_EVENT_VALUE_CHANGED || state->syncing_text ||
            !state->mounted)
    {
        return;
    }
    ++state->text_generation;
    state->dirty = true;
    state->abandon_edits = false;
    state->delete_confirmed = false;
    _notes_editor_set_status(state, "编辑中…", APP_UI_STATUS_NEUTRAL);
    if (state->save_timer != NULL && state->resumed)
    {
        lv_timer_set_period(state->save_timer, NOTES_EDITOR_SAVE_DELAY_MS);
        lv_timer_reset(state->save_timer);
        lv_timer_resume(state->save_timer);
    }
}

static void _notes_editor_insert_newline(notes_editor_state_t *state)
{
    if (!state->mounted || state->textarea == NULL ||
            state->load_failed || state->load_pending ||
            lv_obj_has_state(state->textarea, LV_STATE_DISABLED))
    {
        return;
    }
    if (!app_ui_ime_commit(&state->ime) ||
            strlen(lv_textarea_get_text(state->textarea)) >= NOTES_TEXT_MAX_BYTES)
    {
        (void)app_ui_toast_show(state->page.root, NOTES_EDITOR_LIMIT_TEXT);
        return;
    }
    lv_textarea_add_text(state->textarea, "\n");
}

static bool _notes_editor_commit_input(notes_editor_state_t *state)
{
    if (app_ui_ime_commit(&state->ime))
    {
        return true;
    }
    (void)app_ui_toast_show(state->page.root, app_ui_ime_pending_commit_bytes(&state->ime) > 0U ?
                            NOTES_EDITOR_LIMIT_TEXT : "请重新输入");
    return false;
}

static void _notes_editor_keyboard_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->mounted || state->textarea == NULL ||
            state->load_failed || state->load_pending ||
            lv_obj_has_state(state->textarea, LV_STATE_DISABLED))
    {
        return;
    }
    if (!state->ime.visible)
    {
        app_ui_ime_show_for(&state->ime, state->textarea);
        lv_textarea_set_cursor_pos(state->textarea, LV_TEXTAREA_CURSOR_LAST);
        _notes_editor_update_mode(state);
        return;
    }
    if (!_notes_editor_commit_input(state))
    {
        return;
    }
    app_ui_ime_hide(&state->ime);
    _notes_editor_update_mode(state);
}

static void _notes_editor_retry_event(lv_event_t *event);
static void _notes_editor_discard_event(lv_event_t *event);
static void _notes_editor_delete_confirm_event(lv_event_t *event);
static void _notes_editor_delete_cancel_event(lv_event_t *event);

static void _notes_editor_show_failure(notes_editor_state_t *state,
                                       notes_editor_failure_kind_t kind)
{
    if (state == NULL || state->failure_sheet != NULL || !state->mounted ||
            state->page.root == NULL)
    {
        return;
    }
    const char *title = "保存失败";
    const char *message = "无法写入存储，内容仍保留";
    if (kind == NOTES_EDITOR_FAILURE_LOAD)
    {
        title = "加载失败";
        message = "无法读取备忘录存储，请重试";
    }
    else if (kind == NOTES_EDITOR_FAILURE_DELETE)
    {
        title = "删除失败";
        message = "未能删除，原记录仍保留";
    }
    else
    {
        kind = NOTES_EDITOR_FAILURE_SAVE;
    }
    state->failure_kind = kind;
    state->failure_sheet = app_ui_sheet_open(state->page.root, title, message);
    if (state->failure_sheet == NULL)
    {
        return;
    }
    lv_obj_t *retry = app_ui_sheet_add_action(state->failure_sheet, "重试",
        false, _notes_editor_retry_event, state);
    if (retry != NULL)
    {
        app_ui_button_set_kind(retry, APP_UI_BUTTON_PRIMARY);
    }
    (void)app_ui_sheet_add_action(state->failure_sheet, "放弃并返回", true,
                                  _notes_editor_discard_event, state);
}

static void _notes_editor_show_delete_confirmation(
    notes_editor_state_t *state)
{
    if (state == NULL || state->delete_sheet != NULL || !state->mounted ||
            state->page.root == NULL)
    {
        return;
    }
    const notes_record_t *record = state->job_active ? NULL : notes_store_find(state->id);
    char preview[NOTES_PREVIEW_BYTES] = {0};
    if (record != NULL)
    {
        notes_preview(record->text, preview);
    }
    state->delete_sheet = app_ui_sheet_open(state->page.root, "删除这条备忘录？", preview);
    if (state->delete_sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_message(state->delete_sheet, "内容已清空，返回将删除");
    (void)app_ui_sheet_add_action(state->delete_sheet, "删除并返回", true,
                                  _notes_editor_delete_confirm_event, state);
    (void)app_ui_sheet_add_action(state->delete_sheet, "继续编辑", false,
                                  _notes_editor_delete_cancel_event, state);
}

static void _notes_editor_continue_pending_intent(
    notes_editor_state_t *state)
{
    if (state == NULL || !state->intent_after_delete)
    {
        return;
    }
    const notes_editor_arg_t next = state->pending_intent;
    state->pending_intent = (notes_editor_arg_t)
    {
        0
    };
    state->intent_after_delete = false;
    state->session_initialized = true;
    (void)_notes_editor_open(state, next);
}

static void _notes_editor_delete_confirm_event(lv_event_t *event)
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
    _notes_editor_dismiss_delete_sheet(state);
    if (state->intent_after_delete)
    {
        state->delete_confirmed = true;
        const esp_err_t result = _notes_editor_leave(state, true, NULL);
        state->delete_confirmed = false;
        if (result == ESP_OK)
        {
            _notes_editor_continue_pending_intent(state);
        }
        return;
    }
    state->delete_confirmed = true;
    if (app_ui_request_back_checked() != ESP_OK)
    {
        state->delete_confirmed = false;
        if (state->page.root != NULL)
        {
            (void)app_ui_toast_show(state->page.root, "暂时无法返回");
        }
    }
}

static void _notes_editor_delete_cancel_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    _notes_editor_dismiss_delete_sheet(state);
    state->delete_confirmed = false;
    app_ui_ime_show_for(&state->ime, state->textarea);
    _notes_editor_update_mode(state);
    if (state->intent_after_delete)
    {
        state->intent_after_delete = false;
        state->pending_intent = (notes_editor_arg_t)
        {
            0
        };
        if (state->resumed && state->save_timer != NULL && state->dirty &&
                !state->job_active && !state->load_failed &&
                !_notes_editor_text_blank(state->textarea))
        {
            _notes_editor_schedule_save(state, NOTES_EDITOR_SAVE_DELAY_MS);
        }
        if (state->resumed && state->job_active)
        {
            _notes_editor_start_poll(state);
        }
    }
}

static void _notes_editor_retry_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_editor_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->mounted || state->failure_sheet == NULL)
    {
        return;
    }
    if (state->job_active)
    {
        return;
    }
    if (state->load_failed || state->failure_kind == NOTES_EDITOR_FAILURE_LOAD)
    {
        const notes_editor_arg_t target = state->load_request;
        _notes_editor_dismiss_failure_sheet(state);
        state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
        (void)_notes_editor_open(state, target);
        return;
    }
    if (state->failure_kind == NOTES_EDITOR_FAILURE_DELETE)
    {
        if (_notes_editor_leave(state, true, NULL) == ESP_OK)
        {
            _notes_editor_dismiss_failure_sheet(state);
            _notes_editor_continue_pending_intent(state);
        }
        return;
    }
    if (_notes_editor_leave(state, true, NULL) == ESP_OK)
    {
        _notes_editor_dismiss_failure_sheet(state);
        state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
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
    const notes_editor_failure_kind_t kind = state->failure_kind;
    state->abandon_edits = true;
    state->delete_confirmed = false;
    state->intent_after_delete = false;
    state->pending_intent = (notes_editor_arg_t)
    {
        0
    };
    _notes_editor_dismiss_failure_sheet(state);
    state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
    _notes_editor_dismiss_delete_sheet(state);
    if (app_ui_request_back_checked() != ESP_OK)
    {
        state->abandon_edits = false;
        if (kind != NOTES_EDITOR_FAILURE_NONE)
        {
            _notes_editor_show_failure(state, kind);
        }
        else if (state->page.root != NULL)
        {
            (void)app_ui_toast_show(state->page.root, "暂时无法返回");
        }
    }
}

static void _notes_editor_new_intent(
    const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    notes_editor_arg_t argument = {.note_id = 0U};
    (void)notes_editor_arg_read(context->arguments, &argument);
    if (!state->mounted || state->textarea == NULL)
    {
        state->pending_intent = argument;
        state->intent_pending = true;
        return;
    }
    if (!state->abandon_edits && !_notes_editor_commit_input(state))
    {
        return;
    }
    const bool ime_was_visible = state->ime.visible;
    if (state->save_timer != NULL)
    {
        lv_timer_pause(state->save_timer);
    }
    if (state->poll_timer != NULL)
    {
        lv_timer_pause(state->poll_timer);
    }
    app_ui_ime_hide(&state->ime);
    _notes_editor_update_mode(state);
    if (!state->abandon_edits)
    {
        bool confirm_required = false;
        const esp_err_t result = _notes_editor_leave(state, false,
            &confirm_required);
        if (result != ESP_OK)
        {
            if (state->resumed)
            {
                if (state->job_active)
                {
                    _notes_editor_start_poll(state);
                }
                else if (state->dirty && state->failure_sheet == NULL &&
                         state->save_timer != NULL &&
                         !_notes_editor_text_blank(state->textarea))
                {
                    _notes_editor_schedule_save(state,
                                                NOTES_EDITOR_SAVE_DELAY_MS);
                }
                if (ime_was_visible && state->textarea != NULL &&
                        !lv_obj_has_state(state->textarea,
                                          LV_STATE_DISABLED))
                {
                    app_ui_ime_show_for(&state->ime, state->textarea);
                    _notes_editor_update_mode(state);
                }
            }
            return;
        }
        if (confirm_required)
        {
            state->pending_intent = argument;
            state->intent_after_delete = true;
            if (state->resumed)
            {
                if (state->job_active)
                {
                    _notes_editor_start_poll(state);
                }
                if (ime_was_visible && state->textarea != NULL &&
                        !lv_obj_has_state(state->textarea,
                                          LV_STATE_DISABLED))
                {
                    app_ui_ime_show_for(&state->ime, state->textarea);
                    _notes_editor_update_mode(state);
                }
            }
            _notes_editor_show_delete_confirmation(state);
            return;
        }
    }
    if (state->abandon_edits && state->job_active)
    {
        (void)_notes_editor_drain_job(state, false);
    }
    _notes_editor_dismiss_failure_sheet(state);
    state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
    _notes_editor_dismiss_delete_sheet(state);
    state->intent_after_delete = false;
    state->pending_intent = (notes_editor_arg_t)
    {
        0
    };
    state->session_initialized = true;
    (void)_notes_editor_open(state, argument);
}

static void _notes_editor_mount(const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    state->mounted = false;
    state->resumed = false;
    memset(&state->ime, 0, sizeof(state->ime));
    state->textarea = NULL;
    state->keyboard_action = NULL;
    state->keyboard_open = false;
    state->save_timer = NULL;
    state->poll_timer = NULL;
    state->failure_sheet = NULL;
    state->delete_sheet = NULL;
    state->job_active = false;
    state->job_kind = NOTES_JOB_KIND_LOAD;
    state->syncing_text = false;
    state->load_failed = false;
    state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
    state->last_error = ESP_OK;
    state->dirty = false;
    state->abandon_edits = false;
    state->load_pending = false;
    state->intent_after_delete = false;
    state->delete_confirmed = false;
    state->text_generation = 0U;
    state->job_generation = 0U;
    app_ui_page_create_task(&state->page, "备忘录", APP_UI_PAGE_FOCUS);
    if (state->page.root == NULL || state->page.content == NULL)
    {
        LOG_E("notes editor page allocation failed");
        return;
    }
    app_ui_page_set_palette(&state->page, &notes_palette);
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_NONE);
    lv_obj_set_scrollable(state->page.content, false);
    lv_obj_set_clickable(state->page.content, false);
    lv_label_set_long_mode(state->page.title, LV_LABEL_LONG_WRAP);

    if (app_ui_ime_create(&state->page, &state->ime) != ESP_OK)
    {
        LOG_E("notes editor IME allocation failed");
        app_ui_page_set_subtitle(&state->page, "界面初始化失败");
        (void)app_ui_add_empty_state(state->page.content, "无法打开备忘录",
                                     "界面初始化失败");
        state->mounted = true;
        return;
    }
    const app_ui_ime_textarea_config_t config =
    {
        .initial_text = NULL,
        .max_length = 0U,
        .max_bytes = NOTES_TEXT_MAX_BYTES,
        .password = false,
        .allow_chinese = true,
        .default_language = APP_UI_IME_LANGUAGE_ZH,
        .multiline = true,
        .enter_newline = true,
    };
    state->textarea = app_ui_ime_add_textarea(&state->ime,
        state->page.content,
        &config);
    if (state->textarea == NULL)
    {
        LOG_E("notes editor textarea allocation failed");
        app_ui_page_set_subtitle(&state->page, "界面初始化失败");
        (void)app_ui_add_empty_state(state->page.content, "无法打开备忘录",
                                     "界面初始化失败");
        state->mounted = true;
        return;
    }
    lv_obj_set_style_bg_color(state->page.content, lv_color_hex(NOTES_COLOR_PAPER), 0);
    lv_obj_set_style_bg_opa(state->page.content, LV_OPA_COVER, 0);
    lv_obj_set_click_focusable(state->textarea, false);
    lv_obj_set_style_text_color(state->textarea, lv_color_hex(NOTES_COLOR_INK), 0);
    lv_obj_set_style_text_color(state->textarea, lv_color_hex(NOTES_COLOR_SECONDARY),
                                LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_side(state->textarea, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
    lv_obj_set_style_border_color(state->textarea, lv_color_hex(0xB54924), LV_PART_CURSOR);
    lv_obj_set_style_bg_color(state->textarea, lv_color_hex(NOTES_COLOR_GOLD), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(state->textarea, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(state->textarea, 0, 0);
    lv_obj_set_style_pad_all(state->textarea, 4, 0);
    lv_obj_set_style_pad_left(state->textarea, 12, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_line_space(state->textarea, 8, 0);
    lv_obj_set_width(state->textarea, LV_PCT(100));
    lv_obj_set_height(state->textarea, 0);
    lv_obj_set_flex_grow(state->textarea, 1);
    lv_obj_set_scroll_dir(state->textarea, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(state->textarea, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(state->textarea, _notes_editor_text_event,
                        LV_EVENT_ALL, state);
    state->keyboard_action = app_ui_page_set_action(&state->page, APP_IMAGE_UI_EDIT, LV_SYMBOL_EDIT,
        _notes_editor_keyboard_event, state);
    app_ui_button_set_kind(state->keyboard_action, APP_UI_BUTTON_PRIMARY);
    app_ui_icon_button_set_color(state->keyboard_action, NOTES_COLOR_BACKGROUND);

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
    if (state->retained_text != NULL)
    {
        state->syncing_text = true;
        lv_textarea_set_text(state->textarea, state->retained_text);
        _notes_editor_present(state);
        state->syncing_text = false;
        state->dirty = true;
        _notes_editor_set_status(state, "保存失败", APP_UI_STATUS_ERROR);
        _notes_editor_show_failure(state, NOTES_EDITOR_FAILURE_SAVE);
        return;
    }
    notes_editor_arg_t argument = {.note_id = state->id, .draft_flags = state->flags};
    if (state->intent_pending)
    {
        argument = state->pending_intent;
        state->intent_pending = false;
    }
    else if (!state->session_initialized)
    {
        (void)notes_editor_arg_read(context->arguments, &argument);
    }
    state->session_initialized = true;
    (void)_notes_editor_open(state, argument);
}

static void _notes_editor_resume(const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    state->resumed = true;
    /* A failed screen transition can unmount a new view before RESUME. */
    if (state->retained_text != NULL && state->textarea != NULL)
    {
        free(state->retained_text);
        state->retained_text = NULL;
    }
    if (state->job_active)
    {
        _notes_editor_start_poll(state);
        return;
    }
    if (state->id == 0U && state->textarea != NULL && !state->load_failed &&
            state->failure_sheet == NULL)
    {
        app_ui_ime_show_for(&state->ime, state->textarea);
        _notes_editor_update_mode(state);
    }
    if (state->dirty && state->textarea != NULL &&
            state->save_timer != NULL && state->failure_sheet == NULL &&
            !state->load_failed &&
            !_notes_editor_text_blank(state->textarea))
    {
        _notes_editor_schedule_save(state, NOTES_EDITOR_SAVE_DELAY_MS);
    }
}

static esp_err_t _notes_editor_retain_draft(notes_editor_state_t *state)
{
    if (!state->dirty || state->load_failed || _notes_editor_text_blank(state->textarea))
    {
        return ESP_OK;
    }
    const char *text = lv_textarea_get_text(state->textarea);
    const size_t bytes = strlen(text) + 1U;
    state->retained_text = malloc(bytes);
    if (state->retained_text == NULL)
    {
        state->resumed = true;
        return ESP_ERR_NO_MEM;
    }
    memcpy(state->retained_text, text, bytes);
    app_manager_this_page_require_retention();
    return ESP_OK;
}

static esp_err_t _notes_editor_pause(
    const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    const bool suspend_gate_closed = app_manager_navigation_is_suspend_gate_closed();
    if (state->retained_text != NULL)
    {
        /* The previous remount could not allocate an editor. */
        if (!suspend_gate_closed)
        {
            return ESP_ERR_INVALID_STATE;
        }
        app_manager_this_page_require_retention();
        return ESP_OK;
    }
    if (!state->abandon_edits && !_notes_editor_commit_input(state) && !suspend_gate_closed)
    {
        return ESP_ERR_INVALID_STATE;
    }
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
    _notes_editor_update_mode(state);
    if (state->abandon_edits || !state->mounted ||
            state->textarea == NULL)
    {
        return ESP_OK;
    }
    if (state->failure_sheet != NULL)
    {
        if (suspend_gate_closed)
        {
            return _notes_editor_retain_draft(state);
        }
        state->resumed = true;
        return ESP_ERR_INVALID_STATE;
    }
    if (state->delete_sheet != NULL)
    {
        if (suspend_gate_closed)
        {
            return ESP_OK;
        }
        state->resumed = true;
        return ESP_ERR_INVALID_STATE;
    }
    bool confirm_required = false;
    const esp_err_t result = _notes_editor_leave(
                                 state, state->delete_confirmed,
                                 &confirm_required);
    if (confirm_required && !suspend_gate_closed)
    {
        state->resumed = true;
        _notes_editor_show_delete_confirmation(state);
        return ESP_ERR_INVALID_STATE;
    }
    if (result != ESP_OK)
    {
        if (suspend_gate_closed)
        {
            return _notes_editor_retain_draft(state);
        }
        state->resumed = true;
        _notes_editor_show_failure(state,
                                   state->failure_kind != NOTES_EDITOR_FAILURE_NONE ?
                                   state->failure_kind : NOTES_EDITOR_FAILURE_SAVE);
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
    _notes_editor_dismiss_failure_sheet(state);
    _notes_editor_dismiss_delete_sheet(state);
    app_ui_ime_destroy(&state->ime);
    app_ui_page_destroy(&state->page);
    state->textarea = NULL;
    state->keyboard_action = NULL;
    state->keyboard_open = false;
    state->syncing_text = false;
    state->dirty = false;
    state->delete_confirmed = false;
    state->abandon_edits = false;
    state->load_pending = false;
    state->load_failed = false;
    state->failure_kind = NOTES_EDITOR_FAILURE_NONE;
    state->intent_after_delete = false;
}

static esp_err_t _notes_editor_stop(const app_manager_page_context_t *context)
{
    notes_editor_state_t *state = context->state;
    free(state->retained_text);
    state->retained_text = NULL;
    return ESP_OK;
}

static const app_manager_page_ops_t s_notes_editor_ops =
{
    .mount = _notes_editor_mount,
    .new_intent = _notes_editor_new_intent,
    .resume = _notes_editor_resume,
    .pause = _notes_editor_pause,
    .unmount = _notes_editor_unmount,
    .stop = _notes_editor_stop,
};

const app_manager_page_definition_t notes_editor_page_definition =
{
    .ops = &s_notes_editor_ops,
    .memory_size = sizeof(notes_editor_state_t),
};
