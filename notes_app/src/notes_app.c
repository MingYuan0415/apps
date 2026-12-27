#define DBG_TAG "notes_app"
#include "mt_log.h"

#include "notes_app_internal.h"

#include "app_image_ids.h"
#include "app_manager.h"

#include <string.h>

const app_ui_palette_t notes_palette =
{
    .background = NOTES_COLOR_BACKGROUND,
    .surface = NOTES_COLOR_SURFACE,
    .sheet = 0x22232F,
    .pressed = 0x414351,
    .ink = NOTES_COLOR_PAPER,
    .muted = 0xCAC7D5,
    .accent = NOTES_COLOR_GOLD,
};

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

bool notes_next_line(const char **cursor, const char **start,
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

void notes_preview(const char *text, char *out)
{
    size_t used = 0U;
    for (unsigned line = 0; line < 2U; ++line)
    {
        const char *start;
        size_t length;
        if (!notes_next_line(&text, &start, &length))
        {
            break;
        }
        if (line > 0U)
        {
            out[used++] = '\n';
        }
        if (length <= NOTES_PREVIEW_LINE_BYTES)
        {
            memcpy(out + used, start, length);
            used += length;
            continue;
        }
        /* Preserve both ends when the distinguishing words come last. */
        size_t head = NOTES_PREVIEW_LINE_BYTES * 2U / 3U;
        size_t tail = length - NOTES_PREVIEW_LINE_BYTES / 3U;
        while (((uint8_t)start[head] & 0xC0U) == 0x80U)
        {
            --head;
        }
        while (tail < length && ((uint8_t)start[tail] & 0xC0U) == 0x80U)
        {
            ++tail;
        }
        memcpy(out + used, start, head);
        used += head;
        memcpy(out + used, "…", sizeof("…") - 1U);
        used += sizeof("…") - 1U;
        memcpy(out + used, start + tail, length - tail);
        used += length - tail;
    }
    out[used] = '\0';
}

static void _notes_navigation_complete(esp_err_t result, void *context)
{
    (void)context;
    if (result != ESP_OK)
    {
        LOG_W("notes navigation failed: %s", esp_err_to_name(result));
    }
}

bool notes_editor_arg_read(const app_manager_typed_blob_t *arguments,
                           notes_editor_arg_t *out)
{
    if (arguments == NULL || out == NULL ||
            arguments->version != APP_MANAGER_TYPED_BLOB_VERSION ||
            arguments->type != NOTES_EDITOR_ARG_TYPE ||
            arguments->size != sizeof(notes_editor_arg_t) ||
            arguments->reserved != 0U)
    {
        return false;
    }
    memcpy(out, arguments->payload, sizeof(*out));
    return true;
}

esp_err_t notes_open_editor(uint32_t note_id, uint32_t draft_flags)
{
    const notes_editor_arg_t argument = {.note_id = note_id, .draft_flags = draft_flags};
    app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_NOTES,
        .page_id = "editor",
        .has_arguments = true,
        .arguments =
        {
            .version = APP_MANAGER_TYPED_BLOB_VERSION,
            .type = NOTES_EDITOR_ARG_TYPE,
            .size = sizeof(argument),
        },
        .transition = {.effect = APP_MANAGER_TRANSITION_DEFAULT},
    };
    memcpy(request.arguments.payload, &argument, sizeof(argument));
    return app_manager_navigate_async(&request,
                                      _notes_navigation_complete, NULL);
}

static const app_manager_page_route_t s_notes_routes[] =
{
    {
        .page_id = "root",
        .definition = &notes_list_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = "editor",
        .definition = &notes_editor_page_definition,
        .user_data = NULL,
    },
};

APP_MANAGER_APP_EXPORT_META(notes, APP_IMAGE_NOTES_ICON, "备忘录",
                            APP_MANAGER_ID_NOTES, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_notes_routes, 16U,
                            "待办与笔记");
