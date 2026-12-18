#ifndef __NOTES_APP_INTERNAL_H__
#define __NOTES_APP_INTERNAL_H__

#include <stdbool.h>
#include <stdint.h>

#include "app_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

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
