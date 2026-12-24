#ifndef __NOTES_APP_INTERNAL_H__
#define __NOTES_APP_INTERNAL_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief UTF-8 payload retained from each preview line. */
#define NOTES_PREVIEW_LINE_BYTES 36U
/** @brief Two excerpts, optional ellipses, newline and terminator. */
#define NOTES_PREVIEW_BYTES (2U * (NOTES_PREVIEW_LINE_BYTES + sizeof("…")))

/**
 * @brief Read the next nonblank line of a note.
 * @param cursor advances past the line.
 * @param start receives the first byte.
 * @param length receives the number of bytes before the newline.
 * @return True when a line was found.
 */
bool notes_next_line(const char **cursor, const char **start, size_t *length);

/**
 * @brief Format the first two nonblank lines for review before an action.
 * @param text is the UTF-8 text of the note.
 * @param out receives the preview in a buffer of NOTES_PREVIEW_BYTES.
 */
void notes_preview(const char *text, char *out);

/** @brief 16-bit Typed Blob type for the editor identifier argument. */
#define NOTES_EDITOR_ARG_TYPE 0x4E54U

/** @brief Editor Page launch payload. */
typedef struct notes_editor_arg
{
    uint32_t note_id; /**< Record identifier, or zero for a new draft. */
    uint32_t draft_flags;
} notes_editor_arg_t;

_Static_assert(sizeof(notes_editor_arg_t) == 8U,
               "notes_editor_arg_t must be exactly 8 bytes");

/** @brief Read a validated editor argument from one Typed Blob. */
bool notes_editor_arg_read(const app_manager_typed_blob_t *arguments,
                           notes_editor_arg_t *out);

/**
 * @brief Open the editor Page for one identifier.
 * @param note_id Stored record ID or zero for a new draft.
 * @param draft_flags Initial type of a new draft.
 * @return Immediate navigation admission result.
 */
esp_err_t notes_open_editor(uint32_t note_id, uint32_t draft_flags);

extern const app_manager_page_definition_t notes_list_page_definition;
extern const app_manager_page_definition_t notes_editor_page_definition;

#ifdef __cplusplus
}
#endif

#endif /* __NOTES_APP_INTERNAL_H__ */
