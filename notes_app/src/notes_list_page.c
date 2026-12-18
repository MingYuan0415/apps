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
    lv_obj_t *filters;
    lv_obj_t *footer;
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
    bool pending_only;
    bool filter_changed;
    bool creating_todo;
    int32_t scroll_y[2];
    size_t count_before_create;
} notes_list_state_t;

_Static_assert(sizeof(notes_list_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Notes list state exceeds the lifecycle arena slot");

static void _notes_list_rebuild(notes_list_state_t *state, bool preserve_scroll);
static void _notes_list_schedule(notes_list_state_t *state, uint32_t delete_id);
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
    _notes_list_schedule(state, 0U);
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
    lv_obj_set_style_pad_row(column, 4, 0);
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
    lv_obj_set_style_radius(box, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(box, done ? 0 : 2, 0);
    lv_obj_set_style_border_color(box,
                                  lv_color_hex(done ? APP_UI_COLOR_SUCCESS :
                                          APP_UI_COLOR_RAIN), 0);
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

static lv_obj_t *_notes_list_add_row(notes_list_state_t *state, lv_obj_t *list,
                                     const notes_record_t *record)
{
    if (list == NULL)
    {
        return NULL;
    }
    const bool divider = lv_obj_get_child_count(list) != 0U;
    const bool todo = (record->flags & NOTES_FLAG_TODO) != 0U;
    lv_obj_t *row = lv_button_create(list);
    if (row == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(row);
    app_ui_click_only(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(row, APP_UI_ROW_HEIGHT, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_UI_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_radius(row, APP_UI_RADIUS_CONTROL, LV_STATE_PRESSED);
    if (divider)
    {
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
    }
    lv_obj_set_style_pad_left(row, todo ? 4 : APP_UI_GAP, 0);
    lv_obj_set_style_pad_right(row, 4, 0);
    lv_obj_set_style_pad_ver(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_column(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_user_data(row, (void *)(uintptr_t)record->id);
    lv_obj_add_event_cb(row, _notes_list_row_event, LV_EVENT_CLICKED, state);

    if (todo)
    {
        (void)_notes_list_todo_toggle(row, record, state);
    }
    const bool done = (record->flags & NOTES_FLAG_DONE) != 0U;
    (void)_notes_list_text_column(row, record,
                                  app_ui_font(APP_THEME_FONT_BODY), done);
    (void)_notes_list_more_button(row, record, state);
    return row;
}

static lv_obj_t *_notes_list_add_records(notes_list_state_t *state, bool created)
{
    lv_obj_t *new_row = NULL;
    lv_obj_t *list = state->page.content;
    lv_obj_t *group = NULL;
    bool pinned_group = false;
    uint32_t ids[NOTES_MAX_ITEMS];
    const size_t ordered = notes_store_sorted_ids(ids, NOTES_MAX_ITEMS);
    size_t pending = 0U;
    for (size_t index = 0U; index < ordered; ++index)
    {
        const notes_record_t *record = notes_store_find(ids[index]);
        if (record == NULL)
        {
            continue;
        }
        const bool unfinished = (record->flags & (NOTES_FLAG_TODO | NOTES_FLAG_DONE)) == NOTES_FLAG_TODO;
        if (unfinished)
        {
            ++pending;
        }
        else if (state->pending_only)
        {
            continue;
        }
        const bool pinned = (record->flags & NOTES_FLAG_PINNED) != 0U;
        if (group == NULL || pinned != pinned_group)
        {
            if (pinned)
            {
                lv_obj_t *heading = app_ui_button_row_create(list,
                    lv_font_get_line_height(app_ui_font(APP_THEME_FONT_SMALL)));
                lv_obj_set_flex_align(heading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                                      LV_FLEX_ALIGN_CENTER);
                lv_obj_set_style_pad_column(heading, 4, 0);
                lv_obj_t *icon = app_ui_image(heading, APP_IMAGE_UI_PIN, LV_SYMBOL_LIST, 20);
                app_ui_icon_set_color(icon, APP_UI_COLOR_RAIN);
                lv_obj_t *title = app_ui_add_section(heading, "置顶");
                lv_obj_set_width(title, LV_SIZE_CONTENT);
                lv_obj_set_style_pad_all(title, 0, 0);
                lv_obj_set_style_text_color(title, lv_color_hex(APP_UI_COLOR_RAIN), 0);
            }
            group = app_ui_group_create(list);
            lv_obj_set_gesture_bubble(group, true);
            pinned_group = pinned;
        }
        lv_obj_t *row = _notes_list_add_row(state, group, record);
        if (created && new_row == NULL && !pinned && unfinished == state->creating_todo)
        {
            new_row = row;
        }
    }
    char subtitle[48];
    if (notes_store_is_full())
    {
        (void)snprintf(subtitle, sizeof(subtitle), "%u/%u 已满", (unsigned)ordered,
                       (unsigned)NOTES_MAX_ITEMS);
    }
    else if (pending > 0U)
    {
        (void)snprintf(subtitle, sizeof(subtitle), "%u 条 · 待办 %u", (unsigned)ordered,
                       (unsigned)pending);
    }
    else
    {
        (void)snprintf(subtitle, sizeof(subtitle), "%u 条", (unsigned)ordered);
    }
    app_ui_page_set_subtitle(&state->page, subtitle);
    if (ordered == 0U || (state->pending_only && pending == 0U))
    {
        lv_obj_t *empty = app_ui_add_empty_state(list, ordered == 0U ? "还没有备忘录" :
            "没有未完成的待办", ordered == 0U ? "记下想法，或添加待办" : "到“全部”查看所有记录");
        lv_obj_set_style_pad_top(empty, APP_UI_GAP, 0);
        lv_obj_set_flex_grow(empty, 1);
        if (ordered == 0U)
        {
            lv_obj_t *icon = app_ui_image(empty, APP_IMAGE_NOTES_ICON, LV_SYMBOL_FILE, 64);
            lv_obj_move_to_index(icon, 0);
        }
    }
    const size_t completed = notes_store_completed_count();
    if (!state->pending_only && completed > 0U)
    {
        char clear_text[40];
        (void)snprintf(clear_text, sizeof(clear_text), "清理已完成 (%u)", (unsigned)completed);
        lv_obj_t *row = app_ui_button_row_create(list, APP_UI_CHIP_HEIGHT);
        lv_obj_set_gesture_bubble(row, true);
        (void)app_ui_button_create(row, clear_text, _notes_list_clear_event, state);
    }
    return new_row;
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
    lv_obj_set_style_bg_color(banner, lv_color_hex(APP_UI_COLOR_SUN_TINT), 0);
    lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(banner, APP_UI_GAP, 0);
    lv_obj_set_style_pad_column(banner, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_flex_flow(banner, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(banner, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    app_ui_make_passive(banner, false);

    lv_obj_t *icon = app_ui_image(banner, 0U, LV_SYMBOL_WARNING, 18);
    if (icon != NULL)
    {
        app_ui_icon_set_color(icon, APP_UI_COLOR_SUN);
    }
    char text[96];
    (void)snprintf(text, sizeof(text), "%u 条损坏，原文件已保留",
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
    lv_obj_set_style_text_color(label, lv_color_hex(APP_UI_COLOR_SUN), 0);
    lv_label_set_text(label, text);
    app_ui_make_passive(label, false);
}

static void _notes_list_show_error(notes_list_state_t *state)
{
    lv_obj_t *block = app_ui_add_empty_state(state->page.content, "无法读取备忘录",
        "存储暂时不可用，请重试");
    lv_obj_t *row = app_ui_button_row_create(block, APP_UI_BUTTON_HEIGHT);
    lv_obj_set_style_pad_top(row, APP_UI_GAP_TIGHT, 0);
    lv_obj_t *button = app_ui_button_create(row, "重试", _notes_list_retry_event, state);
    app_ui_button_set_kind(button, APP_UI_BUTTON_PRIMARY);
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
    lv_obj_t *new_row = NULL;
    lv_obj_t *list = state->page.content;
    if (preserve_scroll && state->storage_ok && !state->filter_changed)
    {
        state->scroll_y[state->pending_only] = lv_obj_get_scroll_y(list);
    }
    state->filter_changed = false;
    lv_obj_clean(list);
    state->storage_ok = !state->job_active && !state->load_failed && notes_store_is_initialized();
    const bool populated = state->storage_ok && notes_store_count() > 0U;
    lv_obj_set_hidden(state->filters, !populated);
    lv_obj_set_hidden(state->footer, !state->storage_ok || notes_store_is_full());
    if (!state->storage_ok)
    {
        if (state->load_failed)
        {
            app_ui_page_set_subtitle(&state->page, "加载失败");
            _notes_list_show_error(state);
        }
        else
        {
            app_ui_page_set_subtitle(&state->page, "加载中…");
            (void)app_ui_add_empty_state(list, "正在加载备忘录…", NULL);
        }
    }
    else
    {
        const bool created = state->count_before_create != 0U && notes_store_count() > state->count_before_create;
        if (created)
        {
            state->pending_only = state->pending_only && state->creating_todo;
            state->scroll_y[state->pending_only] = 0;
        }
        state->count_before_create = 0U;
        state->pending_only = populated && state->pending_only;
        app_ui_chip_set_selected(lv_obj_get_child(state->filters, 0), !state->pending_only);
        app_ui_chip_set_selected(lv_obj_get_child(state->filters, 1), state->pending_only);
        if (notes_store_corrupt_count() > 0U)
        {
            _notes_list_add_warning(list, notes_store_corrupt_count());
        }
        new_row = _notes_list_add_records(state, created);
    }
    lv_obj_update_layout(list);
    const int32_t travel = lv_obj_get_scroll_y(list) + lv_obj_get_scroll_bottom(list);
    if (travel <= 0)
    {
        state->scroll_y[state->pending_only] = 0;
    }
    lv_obj_set_scrollable(list, travel > 0);
    lv_obj_set_scroll_dir(list, travel > 0 ? LV_DIR_VER : LV_DIR_NONE);
    lv_obj_scroll_to_y(list, state->storage_ok ? state->scroll_y[state->pending_only] : 0, LV_ANIM_OFF);
    if (new_row != NULL)
    {
        lv_obj_scroll_to_view_recursive(new_row, LV_ANIM_OFF);
    }
}

static void _notes_list_filter_event(lv_event_t *event)
{
    notes_list_state_t *state = lv_event_get_user_data(event);
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_GESTURE)
    {
        lv_indev_wait_release(lv_indev_active());
        return;
    }
    const bool pending = code == LV_EVENT_GESTURE_LEFT ||
                         (code == LV_EVENT_CLICKED && lv_event_get_current_target(event) == lv_obj_get_child(state->filters, 1));
    if (state->job_active || !state->storage_ok || notes_store_count() == 0U || state->pending_only == pending)
    {
        return;
    }
    state->scroll_y[state->pending_only] = lv_obj_get_scroll_y(state->page.content);
    state->pending_only = pending;
    state->filter_changed = true;
    state->rebuild_pending = true;
    _notes_list_schedule(state, 0U);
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
            _notes_list_schedule(state, 0U);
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

static void _notes_list_schedule(notes_list_state_t *state, uint32_t delete_id)
{
    if (state == NULL)
    {
        return;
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
        _notes_list_schedule(state, 0U);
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
    if (notes_open_editor(id, 0U) != ESP_OK)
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
        _notes_list_schedule(state, 0U);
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
        _notes_list_schedule(state, 0U);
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
        _notes_list_schedule(state, id);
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
        _notes_list_schedule(state, 0U);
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
        _notes_list_schedule(state, 0U);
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
    char message[64];
    (void)snprintf(message, sizeof(message), "共 %u 条，清理后无法恢复",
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
    if (state == NULL || state->job_active || !state->storage_ok || notes_store_is_full())
    {
        return;
    }
    const bool todo = lv_event_get_current_target(event) == lv_obj_get_child(state->footer, 1);
    if (notes_open_editor(0U, todo ? NOTES_FLAG_TODO : 0U) != ESP_OK)
    {
        _notes_list_toast(state, "暂时无法打开");
        return;
    }
    state->count_before_create = notes_store_count();
    state->creating_todo = todo;
}

static void _notes_list_mount(const app_manager_page_context_t *context)
{
    notes_list_state_t *state = context->state;
    app_ui_page_create(&state->page, "备忘录", true);
    if (state->page.root == NULL || state->page.content == NULL)
    {
        return;
    }
    app_ui_page_set_subtitle(&state->page, "加载中…");
    lv_label_set_long_mode(state->page.title, LV_LABEL_LONG_WRAP);
    state->filters = app_ui_chip_row_create(state->page.root);
    lv_obj_move_to_index(state->filters, 1);
    lv_obj_set_width(state->filters, LV_PCT(90));
    lv_obj_set_flex_align(state->page.root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(state->filters, 4, 0);
    lv_obj_set_flex_flow(state->page.header_text, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state->page.header_text, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_width(state->page.title, LV_SIZE_CONTENT);
    lv_obj_set_width(state->page.subtitle, LV_SIZE_CONTENT);
    (void)app_ui_chip_create(state->filters, "全部", _notes_list_filter_event, state);
    (void)app_ui_chip_create(state->filters, "待办", _notes_list_filter_event, state);
    lv_obj_set_hidden(state->filters, true);
    lv_obj_add_event_cb(state->page.content, _notes_list_filter_event, LV_EVENT_GESTURE, state);
    lv_obj_add_event_cb(state->page.content, _notes_list_filter_event, LV_EVENT_GESTURE_LEFT, state);
    lv_obj_add_event_cb(state->page.content, _notes_list_filter_event, LV_EVENT_GESTURE_RIGHT, state);
    lv_obj_set_style_pad_bottom(state->page.content, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_row(state->page.content, APP_UI_GAP_TIGHT, 0);
    state->footer = app_ui_button_row_create(state->page.root, APP_UI_ROW_HEIGHT + 4 + APP_UI_PAGE_MARGIN);
    lv_obj_set_style_pad_hor(state->footer, APP_UI_PAGE_MARGIN, 0);
    lv_obj_set_style_pad_top(state->footer, 4, 0);
    lv_obj_set_style_pad_bottom(state->footer, APP_UI_PAGE_MARGIN, 0);
    lv_obj_t *note = app_ui_button_create(state->footer, "写笔记", _notes_list_plus_event, state);
    app_ui_button_set_kind(note, APP_UI_BUTTON_PRIMARY);
    (void)app_ui_button_create(state->footer, "加待办", _notes_list_plus_event, state);
    lv_obj_set_hidden(state->footer, true);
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
        _notes_list_schedule(state, 0U);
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
    if (state->storage_ok)
    {
        state->scroll_y[state->pending_only] = lv_obj_get_scroll_y(state->page.content);
    }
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
    *state = (notes_list_state_t)
    {
        .count_before_create = state->count_before_create,
        .pending_only = state->pending_only,
        .creating_todo = state->creating_todo,
        .scroll_y = {state->scroll_y[0], state->scroll_y[1]},
    };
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
