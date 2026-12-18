#include "notes_app_internal.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "notes_job.h"
#include "notes_store.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NOTES_LIST_POLL_PERIOD_MS 50U
#define NOTES_LIST_ROW_TOUCH 44
/* The visible control stays 44 px; 4 px each side gives a 52 px hit target
 * (6 mm at 220 DPI) without narrowing the text column or raising row height. */
#define NOTES_LIST_ROW_EXT_CLICK 4
#define NOTES_LIST_PREVIEW_BYTES 54U

typedef struct notes_list_state
{
    app_ui_page_t page;
    lv_obj_t *action_sheet;
    lv_obj_t *delete_sheet;
    lv_obj_t *clear_sheet;
    lv_timer_t *timer;
    uint32_t action_id;
    uint32_t delete_id;
    uint32_t pending_delete_id;
    notes_job_kind_t job_kind;
    bool storage_ok;
    bool loading;
    bool load_failed;
    bool job_active;
    bool mounted;
    bool resumed;
    bool timer_scheduled;
    bool rebuild_pending;
} notes_list_state_t;

_Static_assert(sizeof(notes_list_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Notes list state exceeds the lifecycle arena slot");

static void _notes_list_rebuild(notes_list_state_t *state, bool preserve_scroll);
static void _notes_list_schedule(notes_list_state_t *state, bool rebuild,
                                 uint32_t delete_id);
static void _notes_list_request_load(notes_list_state_t *state);
static void _notes_list_apply_job_result(notes_list_state_t *state,
        const notes_job_result_t *result);
static void _notes_list_open_delete_sheet(notes_list_state_t *state,
        uint32_t id);
static void _notes_list_clear_event(lv_event_t *event);
static void _notes_list_plus_event(lv_event_t *event);
static void _notes_list_retry_event(lv_event_t *event);

static void _notes_list_toast(notes_list_state_t *state, const char *text)
{
    if (state->mounted && state->page.root != NULL && text != NULL)
    {
        (void)app_ui_toast_show(state->page.root, text);
    }
}

static void _notes_list_dismiss(notes_list_state_t *state, lv_obj_t **sheet)
{
    if (state == NULL || sheet == NULL || *sheet == NULL)
    {
        return;
    }
    app_ui_sheet_dismiss(*sheet);
    *sheet = NULL;
}

static void _notes_list_request_load(notes_list_state_t *state)
{
    if (state == NULL || state->job_active || state->loading)
    {
        return;
    }
    state->loading = true;
    state->load_failed = false;
    state->storage_ok = false;
    const esp_err_t result = notes_job_submit_load();
    if (result != ESP_OK)
    {
        state->loading = false;
        state->load_failed = true;
        return;
    }
    state->job_active = true;
    state->job_kind = NOTES_JOB_KIND_LOAD;
    _notes_list_schedule(state, false, 0U);
}

static void _notes_list_apply_job_result(notes_list_state_t *state,
        const notes_job_result_t *result)
{
    if (state == NULL || result == NULL)
    {
        return;
    }
    switch (result->kind)
    {
    case NOTES_JOB_KIND_LOAD:
        state->loading = false;
        state->load_failed = result->status != ESP_OK;
        state->storage_ok = result->status == ESP_OK;
        state->rebuild_pending = true;
        break;
    case NOTES_JOB_KIND_UPDATE:
        if (result->status == ESP_OK)
        {
            state->rebuild_pending = true;
        }
        else
        {
            _notes_list_toast(state, "保存失败");
        }
        break;
    case NOTES_JOB_KIND_DELETE:
        if (result->status == ESP_OK)
        {
            state->rebuild_pending = true;
        }
        else
        {
            _notes_list_toast(state, "删除失败");
        }
        break;
    case NOTES_JOB_KIND_CLEAR_COMPLETED:
        if (result->status == ESP_OK)
        {
            char text[64];
            if (result->failed == 0U)
            {
                (void)snprintf(text, sizeof(text), "已清理 %u 条",
                               (unsigned)result->removed);
            }
            else
            {
                (void)snprintf(text, sizeof(text), "%u 条已清理，%u 条失败",
                               (unsigned)result->removed,
                               (unsigned)result->failed);
            }
            _notes_list_toast(state, text);
        }
        else
        {
            _notes_list_toast(state, "清理失败");
        }
        state->rebuild_pending = true;
        break;
    default:
        break;
    }
}

static bool _notes_line_blank(const char *start, const char *end)
{
    const uint8_t *cursor = (const uint8_t *)start;
    const uint8_t *limit = (const uint8_t *)end;
    while (cursor < limit)
    {
        if (*cursor == ' ' || *cursor == '\t' || *cursor == '\r')
        {
            ++cursor;
            continue;
        }
        if ((size_t)(limit - cursor) >= 3U && cursor[0] == 0xE3U &&
                cursor[1] == 0x80U && cursor[2] == 0x80U)
        {
            cursor += 3;
            continue;
        }
        return false;
    }
    return true;
}

static bool _notes_next_line(const char **cursor, const char **start,
                             size_t *length)
{
    const char *scan = *cursor;
    while (*scan != '\0')
    {
        const char *line_start = scan;
        while (*scan != '\0' && *scan != '\n')
        {
            ++scan;
        }
        const char *line_end = scan;
        const char *next = *scan == '\n' ? scan + 1 : scan;
        *cursor = next;
        if (!_notes_line_blank(line_start, line_end))
        {
            *start = line_start;
            *length = (size_t)(line_end - line_start);
            return true;
        }
        scan = next;
    }
    return false;
}

static void _notes_list_preview_line(const notes_record_t *record, char *out,
                                     size_t out_size)
{
    if (out == NULL || out_size == 0U)
    {
        return;
    }
    out[0] = '\0';
    if (record == NULL)
    {
        return;
    }
    const char *cursor = record->text;
    const char *start = NULL;
    size_t length = 0U;
    if (!_notes_next_line(&cursor, &start, &length))
    {
        return;
    }
    size_t limit = length;
    bool truncated = false;
    if (limit > NOTES_LIST_PREVIEW_BYTES)
    {
        limit = NOTES_LIST_PREVIEW_BYTES;
        while (limit > 0U &&
                (((unsigned char)start[limit] & 0xC0U) == 0x80U))
        {
            --limit;
        }
        truncated = true;
    }
    if (limit >= out_size)
    {
        limit = out_size - 1U;
        truncated = true;
    }
    memcpy(out, start, limit);
    out[limit] = '\0';
    if (truncated && limit + 3U < out_size)
    {
        out[limit] = (char)0xE2;
        out[limit + 1U] = (char)0x80;
        out[limit + 2U] = (char)0xA6;
        out[limit + 3U] = '\0';
    }
}

static lv_obj_t *_notes_list_text_column(lv_obj_t *row,
        const notes_record_t *record, const lv_font_t *title_font,
        bool done)
{
    lv_obj_t *column = lv_obj_create(row);
    if (column == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(column);
    lv_obj_set_width(column, 0);
    lv_obj_set_flex_grow(column, 1);
    lv_obj_set_height(column, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(column, 2, 0);
    app_ui_make_passive(column, false);

    const char *cursor = record->text;
    const char *title_start = NULL;
    size_t title_len = 0U;
    const char *summary_start = NULL;
    size_t summary_len = 0U;
    const bool has_title = _notes_next_line(&cursor, &title_start,
                                            &title_len);
    const bool has_summary = has_title &&
                             _notes_next_line(&cursor, &summary_start,
                                 &summary_len);

    lv_obj_t *title = lv_label_create(column);
    if (title != NULL)
    {
        lv_obj_set_width(title, LV_PCT(100));
        lv_obj_set_height(title, lv_font_get_line_height(title_font));
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(title, title_font, 0);
        lv_obj_set_style_text_color(title,
                                    lv_color_hex(done ? APP_UI_COLOR_MUTED :
                                            APP_UI_COLOR_TEXT), 0);
        app_ui_make_passive(title, false);
        if (has_title)
        {
            lv_label_set_text_fmt(title, "%.*s", (int)title_len, title_start);
        }
        else
        {
            lv_label_set_text(title, record->text);
        }
    }
    if (has_summary)
    {
        const lv_font_t *summary_font = app_ui_font(APP_THEME_FONT_SMALL);
        lv_obj_t *summary = lv_label_create(column);
        if (summary != NULL)
        {
            lv_obj_set_width(summary, LV_PCT(100));
            lv_obj_set_height(summary,
                              lv_font_get_line_height(summary_font));
            lv_label_set_long_mode(summary, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_font(summary, summary_font, 0);
            lv_obj_set_style_text_color(summary,
                                        lv_color_hex(APP_UI_COLOR_MUTED), 0);
            app_ui_make_passive(summary, false);
            lv_label_set_text_fmt(summary, "%.*s", (int)summary_len,
                                  summary_start);
        }
    }
    return column;
}

static void _notes_list_toggle_event(lv_event_t *event);
static void _notes_list_row_event(lv_event_t *event);
static void _notes_list_more_event(lv_event_t *event);

static lv_obj_t *_notes_list_todo_toggle(lv_obj_t *row,
        const notes_record_t *record, notes_list_state_t *state)
{
    const bool done = (record->flags & NOTES_FLAG_DONE) != 0U;
    lv_obj_t *toggle = lv_button_create(row);
    if (toggle == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(toggle);
    app_ui_click_only(toggle);
    lv_obj_set_size(toggle, NOTES_LIST_ROW_TOUCH, NOTES_LIST_ROW_TOUCH);
    lv_obj_set_ext_click_area(toggle, NOTES_LIST_ROW_EXT_CLICK);
    lv_obj_set_style_radius(toggle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(toggle, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(toggle, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(toggle,
                              lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(toggle, 0, 0);
    lv_obj_set_flex_flow(toggle, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(toggle, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_user_data(toggle, (void *)(uintptr_t)record->id);
    lv_obj_add_event_cb(toggle, _notes_list_toggle_event, LV_EVENT_CLICKED,
                        state);

    lv_obj_t *box = lv_obj_create(toggle);
    if (box == NULL)
    {
        return toggle;
    }
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 28, 28);
    lv_obj_set_style_radius(box, 6, 0);
    lv_obj_set_style_border_width(box, done ? 0 : 2, 0);
    lv_obj_set_style_border_color(box,
                                  lv_color_hex(done ? APP_UI_COLOR_SUCCESS :
                                          APP_UI_COLOR_MUTED), 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(APP_UI_COLOR_SUCCESS), 0);
    lv_obj_set_style_bg_opa(box, done ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    app_ui_make_passive(box, false);
    if (done)
    {
        lv_obj_t *check = app_ui_image(box, APP_IMAGE_UI_CHECK,
                                       LV_SYMBOL_OK, 18);
        if (check != NULL)
        {
            app_ui_icon_set_color(check, APP_UI_COLOR_ON_ACCENT);
            lv_obj_center(check);
        }
    }
    lv_obj_center(box);
    return toggle;
}

static lv_obj_t *_notes_list_leading(lv_obj_t *row,
                                     const notes_record_t *record,
                                     notes_list_state_t *state)
{
    const bool todo = (record->flags & NOTES_FLAG_TODO) != 0U;
    if (todo)
    {
        return _notes_list_todo_toggle(row, record, state);
    }
    lv_obj_t *well = lv_obj_create(row);
    if (well == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(well);
    lv_obj_set_size(well, NOTES_LIST_ROW_TOUCH, NOTES_LIST_ROW_TOUCH);
    lv_obj_set_flex_flow(well, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(well, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(well, false);
    lv_obj_t *icon = app_ui_image(well, APP_IMAGE_UI_FILE, LV_SYMBOL_FILE, 20);
    if (icon != NULL)
    {
        app_ui_icon_set_color(icon, APP_UI_COLOR_MUTED);
        lv_obj_center(icon);
    }
    return well;
}

static lv_obj_t *_notes_list_more_button(lv_obj_t *row,
        const notes_record_t *record, notes_list_state_t *state)
{
    lv_obj_t *button = lv_button_create(row);
    if (button == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(button);
    app_ui_click_only(button);
    lv_obj_set_size(button, NOTES_LIST_ROW_TOUCH, NOTES_LIST_ROW_TOUCH);
    lv_obj_set_ext_click_area(button, NOTES_LIST_ROW_EXT_CLICK);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_user_data(button, (void *)(uintptr_t)record->id);
    lv_obj_add_event_cb(button, _notes_list_more_event, LV_EVENT_CLICKED,
                        state);
    lv_obj_t *icon = app_ui_image(button, APP_IMAGE_UI_MORE, LV_SYMBOL_LIST,
                                  20);
    if (icon != NULL)
    {
        app_ui_icon_set_color(icon, APP_UI_COLOR_MUTED);
        lv_obj_center(icon);
    }
    return button;
}

static void _notes_list_add_row(notes_list_state_t *state, lv_obj_t *list,
                                const notes_record_t *record)
{
    if (list == NULL)
    {
        return;
    }
    lv_obj_t *row = lv_button_create(list);
    if (row == NULL)
    {
        return;
    }
    lv_obj_remove_style_all(row);
    app_ui_click_only(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(row, APP_UI_ROW_HEIGHT, 0);
    lv_obj_set_style_radius(row, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_shadow_width(row, 0, 0);
    lv_obj_set_style_pad_left(row, 8, 0);
    lv_obj_set_style_pad_right(row, 8, 0);
    lv_obj_set_style_pad_top(row, 8, 0);
    lv_obj_set_style_pad_bottom(row, 8, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_user_data(row, (void *)(uintptr_t)record->id);
    lv_obj_add_event_cb(row, _notes_list_row_event, LV_EVENT_CLICKED, state);

    (void)_notes_list_leading(row, record, state);
    const bool done = (record->flags & NOTES_FLAG_DONE) != 0U;
    (void)_notes_list_text_column(row, record,
                                  app_ui_font(APP_THEME_FONT_BODY), done);
    if ((record->flags & NOTES_FLAG_PINNED) != 0U)
    {
        lv_obj_t *pin = app_ui_image(row, APP_IMAGE_UI_PIN, LV_SYMBOL_LIST,
                                     18);
        if (pin != NULL)
        {
            app_ui_icon_set_color(pin, APP_UI_COLOR_RAIN);
        }
    }
    (void)_notes_list_more_button(row, record, state);
}

static lv_obj_t *_notes_list_create_container(notes_list_state_t *state)
{
    lv_obj_t *list = lv_obj_create(state->page.content);
    if (list == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(list);
    lv_obj_set_width(list, LV_PCT(100));
    lv_obj_set_height(list, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(list, APP_UI_GAP_TIGHT, 0);
    app_ui_make_passive(list, false);
    return list;
}

static void _notes_list_add_warning(lv_obj_t *list, size_t corrupt)
{
    lv_obj_t *banner = lv_obj_create(list);
    if (banner == NULL)
    {
        return;
    }
    lv_obj_remove_style_all(banner);
    lv_obj_set_width(banner, LV_PCT(100));
    lv_obj_set_height(banner, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(banner, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_color(banner, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(banner, 1, 0);
    lv_obj_set_style_border_color(banner,
                                  lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
    lv_obj_set_style_border_opa(banner, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(banner, 0, 0);
    lv_obj_set_style_pad_top(banner, APP_UI_GAP, 0);
    lv_obj_set_style_pad_bottom(banner, APP_UI_GAP, 0);
    lv_obj_set_style_pad_left(banner, APP_UI_GAP, 0);
    lv_obj_set_style_pad_right(banner, APP_UI_GAP, 0);
    lv_obj_set_style_pad_column(banner, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(banner, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(banner, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(banner, false);

    lv_obj_t *icon = app_ui_image(banner, 0U, LV_SYMBOL_WARNING, 18);
    if (icon != NULL)
    {
        app_ui_icon_set_color(icon, APP_UI_COLOR_WARNING);
    }
    char text[96];
    (void)snprintf(text, sizeof(text), "%u 条备忘录损坏，原文件保留",
                   (unsigned)corrupt);
    lv_obj_t *label = lv_label_create(banner);
    if (label == NULL)
    {
        return;
    }
    lv_obj_set_width(label, 0);
    lv_obj_set_flex_grow(label, 1);
    lv_obj_set_height(label, LV_SIZE_CONTENT);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_UI_COLOR_WARNING), 0);
    lv_label_set_text(label, text);
    app_ui_make_passive(label, false);
}

static lv_obj_t *_notes_list_show_action_state(lv_obj_t *list,
        const char *title, const char *subtitle, const char *action_text,
        lv_event_cb_t action_cb, notes_list_state_t *state)
{
    lv_obj_t *block = app_ui_add_empty_state(list, title, subtitle);
    if (block == NULL || action_text == NULL || action_cb == NULL)
    {
        return block;
    }
    lv_obj_t *row = app_ui_button_row_create(block, APP_UI_BUTTON_HEIGHT);
    if (row == NULL)
    {
        return block;
    }
    lv_obj_set_style_pad_top(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *button = app_ui_button_create(row, action_text, action_cb, state);
    if (button != NULL)
    {
        app_ui_button_set_kind(button, APP_UI_BUTTON_PRIMARY);
    }
    return block;
}

static void _notes_list_retry_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || !state->mounted || state->job_active ||
            state->loading)
    {
        return;
    }
    _notes_list_request_load(state);
    _notes_list_rebuild(state, true);
}

static void _notes_list_rebuild(notes_list_state_t *state, bool preserve_scroll)
{
    if (state == NULL || state->page.content == NULL)
    {
        return;
    }
    if (state->job_active && state->job_kind != NOTES_JOB_KIND_LOAD)
    {
        state->rebuild_pending = true;
        return;
    }
    state->rebuild_pending = false;
    const int32_t scroll_y = preserve_scroll ?
                             lv_obj_get_scroll_y(state->page.content) : 0;
    lv_obj_clean(state->page.content);

    if (!state->job_active && !state->loading && !state->load_failed &&
            !notes_store_is_initialized())
    {
        _notes_list_request_load(state);
    }
    const bool loading = state->loading ||
                         (state->job_active && state->job_kind == NOTES_JOB_KIND_LOAD);
    state->storage_ok = !loading && !state->load_failed &&
                        notes_store_is_initialized();
    const size_t count = state->storage_ok ? notes_store_count() : 0U;
    if (loading)
    {
        app_ui_page_set_subtitle(&state->page, "加载中…");
    }
    else if (!state->storage_ok)
    {
        app_ui_page_set_subtitle(&state->page, "加载失败");
    }
    else
    {
        char subtitle[24];
        if (notes_store_is_full())
        {
            (void)snprintf(subtitle, sizeof(subtitle), "%u/%u 条",
                           (unsigned)count, (unsigned)NOTES_MAX_ITEMS);
        }
        else
        {
            (void)snprintf(subtitle, sizeof(subtitle), "%u 条",
                           (unsigned)count);
        }
        app_ui_page_set_subtitle(&state->page, subtitle);
    }

    lv_obj_t *list = _notes_list_create_container(state);
    if (list == NULL)
    {
        return;
    }
    if (!state->storage_ok)
    {
        if (loading)
        {
            (void)app_ui_add_empty_state(list, "正在加载备忘录…", NULL);
        }
        else
        {
            (void)_notes_list_show_action_state(list, "无法读取备忘录",
                                                "存储暂时不可用，请重试",
                                                "重试",
                                                _notes_list_retry_event,
                                                state);
        }
    }
    else
    {
        if (notes_store_corrupt_count() > 0U)
        {
            _notes_list_add_warning(list, notes_store_corrupt_count());
        }
        if (count == 0U)
        {
            (void)_notes_list_show_action_state(list, "还没有备忘录",
                                                "记下想法，或添加待办",
                                                "新建笔记或待办",
                                                _notes_list_plus_event,
                                                state);
        }
        else
        {
            uint32_t ids[NOTES_MAX_ITEMS];
            const size_t ordered = notes_store_sorted_ids(ids,
                NOTES_MAX_ITEMS);
            for (size_t index = 0U; index < ordered; ++index)
            {
                const notes_record_t *record = notes_store_find(ids[index]);
                if (record != NULL)
                {
                    _notes_list_add_row(state, list, record);
                }
            }
            if (notes_store_completed_count() > 0U)
            {
                char clear_text[40];
                (void)snprintf(clear_text, sizeof(clear_text),
                               "清理已完成 (%u)",
                               (unsigned)notes_store_completed_count());
                lv_obj_t *row = app_ui_button_row_create(list,
                    APP_UI_CHIP_HEIGHT);
                if (row != NULL)
                {
                    (void)app_ui_button_create(row, clear_text,
                                               _notes_list_clear_event,
                                               state);
                }
            }
        }
    }
    lv_obj_update_layout(state->page.content);
    if (preserve_scroll)
    {
        lv_obj_scroll_to_y(state->page.content, scroll_y, LV_ANIM_OFF);
    }
}

static void _notes_list_timer_callback(lv_timer_t *timer)
{
    notes_list_state_t *state = lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    if (state == NULL)
    {
        return;
    }
    state->timer_scheduled = false;
    if (!state->mounted || !state->resumed || state->page.root == NULL)
    {
        return;
    }
    if (state->job_active)
    {
        notes_job_result_t result;
        const esp_err_t poll = notes_job_poll(&result);
        if (poll == ESP_ERR_NOT_FINISHED)
        {
            _notes_list_schedule(state, false, 0U);
            return;
        }
        state->job_active = false;
        if (poll == ESP_OK)
        {
            _notes_list_apply_job_result(state, &result);
        }
    }
    const uint32_t delete_id = state->pending_delete_id;
    state->pending_delete_id = 0U;
    const bool rebuild = state->rebuild_pending;
    state->rebuild_pending = false;
    if (delete_id != 0U)
    {
        _notes_list_open_delete_sheet(state, delete_id);
    }
    if (rebuild)
    {
        _notes_list_rebuild(state, true);
    }
}

static void _notes_list_schedule(notes_list_state_t *state, bool rebuild,
                                 uint32_t delete_id)
{
    if (state == NULL)
    {
        return;
    }
    if (rebuild)
    {
        state->rebuild_pending = true;
    }
    if (delete_id != 0U)
    {
        state->pending_delete_id = delete_id;
    }
    if (!state->resumed || state->timer == NULL)
    {
        return;
    }
    if (!state->timer_scheduled)
    {
        state->timer_scheduled = true;
        lv_timer_reset(state->timer);
        lv_timer_resume(state->timer);
    }
}

static void _notes_list_toggle_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->job_active || state->loading)
    {
        return;
    }
    lv_obj_t *button = lv_event_get_current_target(event);
    const uint32_t id = (uint32_t)(uintptr_t)lv_obj_get_user_data(button);
    const notes_record_t *record = notes_store_find(id);
    if (record == NULL || (record->flags & NOTES_FLAG_TODO) == 0U)
    {
        return;
    }
    const uint8_t flags = record->flags ^ NOTES_FLAG_DONE;
    if (notes_job_submit_update(id, record->text, flags) == ESP_OK)
    {
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_UPDATE;
        _notes_list_schedule(state, false, 0U);
    }
    else
    {
        _notes_list_toast(state, "保存失败");
    }
}

static void _notes_list_row_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED ||
            lv_event_get_target(event) != lv_event_get_current_target(event))
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    const uint32_t id = (uint32_t)(uintptr_t)lv_obj_get_user_data(
                            lv_event_get_current_target(event));
    if (state == NULL || id == 0U || state->job_active || state->loading)
    {
        return;
    }
    if (notes_open_editor(id) != ESP_OK)
    {
        _notes_list_toast(state, "暂时无法打开");
    }
}

static void _notes_list_sheet_cancel_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    _notes_list_dismiss(state, &state->action_sheet);
    state->action_id = 0U;
}

static void _notes_list_delete_cancel_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    _notes_list_dismiss(state, &state->delete_sheet);
    state->delete_id = 0U;
}

static void _notes_list_clear_cancel_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    _notes_list_dismiss(state, &state->clear_sheet);
}

static void _notes_list_action_pin_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    const uint32_t id = state->action_id;
    _notes_list_dismiss(state, &state->action_sheet);
    state->action_id = 0U;
    if (state->job_active || state->loading)
    {
        _notes_list_toast(state, "正在处理，请稍候");
        return;
    }
    const notes_record_t *record = notes_store_find(id);
    if (record == NULL)
    {
        return;
    }
    const uint8_t flags = record->flags ^ NOTES_FLAG_PINNED;
    if (notes_job_submit_update(id, record->text, flags) == ESP_OK)
    {
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_UPDATE;
        _notes_list_schedule(state, false, 0U);
    }
    else
    {
        _notes_list_toast(state, "保存失败");
    }
}

static void _notes_list_action_todo_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    const uint32_t id = state->action_id;
    _notes_list_dismiss(state, &state->action_sheet);
    state->action_id = 0U;
    if (state->job_active || state->loading)
    {
        _notes_list_toast(state, "正在处理，请稍候");
        return;
    }
    const notes_record_t *record = notes_store_find(id);
    if (record == NULL)
    {
        return;
    }
    uint8_t flags = record->flags ^ NOTES_FLAG_TODO;
    if ((flags & NOTES_FLAG_TODO) == 0U)
    {
        flags &= (uint8_t)~NOTES_FLAG_DONE;
    }
    if (notes_job_submit_update(id, record->text, flags) == ESP_OK)
    {
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_UPDATE;
        _notes_list_schedule(state, false, 0U);
    }
    else
    {
        _notes_list_toast(state, "保存失败");
    }
}

static void _notes_list_action_delete_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    const uint32_t id = state->action_id;
    _notes_list_dismiss(state, &state->action_sheet);
    state->action_id = 0U;
    if (id != 0U)
    {
        _notes_list_schedule(state, false, id);
    }
}

static void _notes_list_delete_confirm_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    const uint32_t id = state->delete_id;
    _notes_list_dismiss(state, &state->delete_sheet);
    state->delete_id = 0U;
    if (id == 0U)
    {
        return;
    }
    if (state->job_active || state->loading)
    {
        _notes_list_toast(state, "正在处理，请稍候");
        return;
    }
    if (notes_job_submit_delete(id) == ESP_OK)
    {
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_DELETE;
        _notes_list_schedule(state, false, 0U);
    }
    else
    {
        _notes_list_toast(state, "删除失败");
    }
}

static void _notes_list_clear_confirm_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL)
    {
        return;
    }
    _notes_list_dismiss(state, &state->clear_sheet);
    if (state->job_active || state->loading)
    {
        _notes_list_toast(state, "正在处理，请稍候");
        return;
    }
    if (notes_job_submit_clear_completed() == ESP_OK)
    {
        state->job_active = true;
        state->job_kind = NOTES_JOB_KIND_CLEAR_COMPLETED;
        _notes_list_schedule(state, false, 0U);
    }
    else
    {
        _notes_list_toast(state, "清理失败");
    }
}

static void _notes_list_open_delete_sheet(notes_list_state_t *state,
        uint32_t id)
{
    const notes_record_t *record = notes_store_find(id);
    if (state == NULL || !state->mounted || state->page.root == NULL ||
            state->job_active || state->loading || record == NULL)
    {
        return;
    }
    _notes_list_dismiss(state, &state->delete_sheet);
    state->delete_id = id;
    char preview[64];
    _notes_list_preview_line(record, preview, sizeof(preview));
    char message[128];
    if (preview[0] != '\0')
    {
        (void)snprintf(message, sizeof(message),
                       "“%s”\n删除后无法恢复", preview);
    }
    else
    {
        (void)snprintf(message, sizeof(message), "删除后无法恢复");
    }
    state->delete_sheet = app_ui_sheet_open(state->page.root,
                                            "删除这条备忘录？",
                                            message);
    if (state->delete_sheet == NULL)
    {
        state->delete_id = 0U;
        return;
    }
    (void)app_ui_sheet_add_action(state->delete_sheet, "删除", true,
                                  _notes_list_delete_confirm_event, state);
    (void)app_ui_sheet_add_action(state->delete_sheet, "取消", false,
                                  _notes_list_delete_cancel_event, state);
}

static void _notes_list_more_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target(event);
    const uint32_t id = (uint32_t)(uintptr_t)lv_obj_get_user_data(button);
    if (state == NULL || id == 0U || state->action_sheet != NULL ||
            state->page.root == NULL || state->job_active || state->loading)
    {
        return;
    }
    const notes_record_t *record = notes_store_find(id);
    if (record == NULL)
    {
        return;
    }
    const bool pinned = (record->flags & NOTES_FLAG_PINNED) != 0U;
    const bool todo = (record->flags & NOTES_FLAG_TODO) != 0U;
    char preview[64];
    _notes_list_preview_line(record, preview, sizeof(preview));
    char message[96];
    if (preview[0] != '\0')
    {
        (void)snprintf(message, sizeof(message), "“%s”", preview);
    }
    else
    {
        message[0] = '\0';
    }
    state->action_id = id;
    state->action_sheet = app_ui_sheet_open(state->page.root,
                                            "备忘录操作",
                                            message[0] != '\0' ?
                                            message : NULL);
    if (state->action_sheet == NULL)
    {
        state->action_id = 0U;
        return;
    }
    (void)app_ui_sheet_add_action(state->action_sheet,
                                  pinned ? "取消置顶" : "置顶", false,
                                  _notes_list_action_pin_event, state);
    (void)app_ui_sheet_add_action(state->action_sheet,
                                  todo ? "转为笔记" : "设为待办", false,
                                  _notes_list_action_todo_event, state);
    (void)app_ui_sheet_add_action(state->action_sheet, "删除", true,
                                  _notes_list_action_delete_event, state);
    (void)app_ui_sheet_add_action(state->action_sheet, "取消", false,
                                  _notes_list_sheet_cancel_event, state);
}

static void _notes_list_clear_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->clear_sheet != NULL || !state->storage_ok ||
            state->page.root == NULL || state->job_active || state->loading)
    {
        return;
    }
    const size_t completed = notes_store_completed_count();
    if (completed == 0U)
    {
        return;
    }
    char message[24];
    (void)snprintf(message, sizeof(message), "共 %u 条",
                   (unsigned)completed);
    state->clear_sheet = app_ui_sheet_open(state->page.root,
                                           "清理已完成事项？", message);
    if (state->clear_sheet == NULL)
    {
        return;
    }
    (void)app_ui_sheet_add_action(state->clear_sheet, "清理", true,
                                  _notes_list_clear_confirm_event, state);
    (void)app_ui_sheet_add_action(state->clear_sheet, "取消", false,
                                  _notes_list_clear_cancel_event, state);
}

static void _notes_list_plus_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    notes_list_state_t *state = lv_event_get_user_data(event);
    if (state == NULL || state->job_active || state->loading)
    {
        return;
    }
    if (!state->storage_ok)
    {
        _notes_list_toast(state, "存储不可用");
        return;
    }
    if (notes_store_is_full())
    {
        _notes_list_toast(state, "最多保存 64 条备忘录");
        return;
    }
    if (notes_open_editor(0U) != ESP_OK)
    {
        _notes_list_toast(state, "暂时无法打开");
    }
}

static void _notes_list_mount(const app_manager_page_context_t *context)
{
    notes_list_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "备忘录", true);
    if (state->page.root == NULL || state->page.content == NULL)
    {
        return;
    }
    app_ui_page_set_subtitle(&state->page, "0 条");
    lv_obj_set_scroll_dir(state->page.content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(state->page.content, LV_SCROLLBAR_MODE_AUTO);
    (void)app_ui_page_set_action(&state->page, APP_IMAGE_UI_PLUS,
                                 LV_SYMBOL_PLUS, _notes_list_plus_event, state);
    state->timer = app_ui_timer_create_passive(_notes_list_timer_callback,
        NOTES_LIST_POLL_PERIOD_MS, state);
    if (state->timer == NULL)
    {
        app_ui_page_set_subtitle(&state->page, "不可用");
        (void)app_ui_add_empty_state(state->page.content, "无法打开备忘录",
                                     "界面初始化失败");
        state->mounted = true;
        return;
    }
    state->mounted = true;
    _notes_list_rebuild(state, false);
}

static void _notes_list_resume(const app_manager_page_context_t *context)
{
    notes_list_state_t *state = context->state;
    state->resumed = true;
    if (!state->mounted || state->timer == NULL)
    {
        return;
    }
    if (!state->job_active && !notes_store_is_initialized())
    {
        state->load_failed = false;
        _notes_list_request_load(state);
    }
    if (state->job_active)
    {
        _notes_list_schedule(state, false, 0U);
        if (state->job_kind == NOTES_JOB_KIND_LOAD)
        {
            _notes_list_rebuild(state, true);
        }
        return;
    }
    if (state->timer_scheduled && state->timer != NULL)
    {
        lv_timer_reset(state->timer);
        lv_timer_resume(state->timer);
    }
    _notes_list_rebuild(state, true);
}

static esp_err_t _notes_list_pause(
    const app_manager_page_context_t *context)
{
    notes_list_state_t *state = context->state;
    state->resumed = false;
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    if (state->job_active)
    {
        notes_job_result_t result;
        const esp_err_t wait = notes_job_wait(&result);
        state->job_active = false;
        if (wait == ESP_OK)
        {
            _notes_list_apply_job_result(state, &result);
        }
    }
    return ESP_OK;
}

static void _notes_list_unmount(const app_manager_page_context_t *context)
{
    notes_list_state_t *state = context->state;
    state->mounted = false;
    state->resumed = false;
    if (state->job_active)
    {
        notes_job_result_t result;
        (void)notes_job_wait(&result);
        state->job_active = false;
    }
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
        state->timer = NULL;
    }
    state->timer_scheduled = false;
    _notes_list_dismiss(state, &state->action_sheet);
    _notes_list_dismiss(state, &state->delete_sheet);
    _notes_list_dismiss(state, &state->clear_sheet);
    app_ui_page_destroy(&state->page);
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_notes_list_ops =
{
    .mount = _notes_list_mount,
    .resume = _notes_list_resume,
    .pause = _notes_list_pause,
    .unmount = _notes_list_unmount,
};

const app_manager_page_definition_t notes_list_page_definition =
{
    .ops = &s_notes_list_ops,
    .memory_size = sizeof(notes_list_state_t),
};
