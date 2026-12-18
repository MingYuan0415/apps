#ifndef __NOTES_STORE_H__
#define __NOTES_STORE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum number of records retained in memory. */
#define NOTES_MAX_ITEMS 64U

/** @brief Maximum UTF-8 byte length of one record. */
#define NOTES_TEXT_MAX_BYTES 2048U

/** @brief Maximum legal key files retained as used IDs during one load. */
#define NOTES_STORE_MAX_USED_IDS 256U

/** @brief Cooperative cancellation callback for long store operations. */
typedef bool (*notes_store_cancel_fn_t)(void *context);

/** @brief Record is a to-do item instead of a plain note. */
#define NOTES_FLAG_TODO 0x01U

/** @brief To-do item is completed; cleared when TODO is clear. */
#define NOTES_FLAG_DONE 0x02U

/** @brief Record stays ahead of every non-pinned record. */
#define NOTES_FLAG_PINNED 0x04U

/** @brief One note record stored in the process-owned store. */
typedef struct notes_record
{
    uint32_t id;       /**< Stable record identifier. */
    uint8_t flags;     /**< Normalized NOTES_FLAG_* bits. */
    uint16_t text_len; /**< UTF-8 text length in bytes. */
    char text[];       /**< NUL-terminated UTF-8 text. */
} notes_record_t;

/**
 * @brief Load records from app_storage.
 *
 * Successful initialization stays active until notes_store_deinit(). A failed
 * call frees partial state and may be retried. Loading stops early when the
 * cancellation callback returns true when provided.
 *
 * @note Store state is not internally locked. Call store mutations only from
 *       the single chore worker and read the visible records only on the UI
 *       worker after the corresponding notes_job result completes.
 *
 * @return ESP_OK on success; ESP_ERR_INVALID_STATE when app_storage is not
 *         initialized or loading was cancelled; ESP_ERR_NO_MEM when legal key
 *         files exceed NOTES_STORE_MAX_USED_IDS or memory; another storage
 *         error when a file read fails.
 */
esp_err_t notes_store_init(void);

/**
 * @brief Load records while polling a cooperative cancellation callback.
 *
 * @param cancelled optional callback polled between files; true aborts load.
 * @param context passed to @p cancelled.
 * @return As notes_store_init(), with ESP_ERR_INVALID_STATE when cancelled.
 */
esp_err_t notes_store_init_ex(notes_store_cancel_fn_t cancelled,
                              void *context);

/** @brief Report whether the store has loaded successfully. */
bool notes_store_is_initialized(void);

/** @brief Drop all in-memory records so a later init reloads app_storage. */
void notes_store_deinit(void);

/**
 * @brief Create and persist a new record.
 *
 * @param text is non-blank UTF-8 text of at most NOTES_TEXT_MAX_BYTES bytes.
 * @param flags is a combination of NOTES_FLAG_* bits.
 * @param id_out receives the allocated identifier when non-NULL.
 * @return ESP_OK on success; ESP_ERR_NO_MEM when the record limit is reached;
 *         ESP_ERR_INVALID_ARG for empty/blank text or unknown flags;
 *         ESP_ERR_INVALID_SIZE for oversized text; storage errors otherwise.
 */
esp_err_t notes_store_create(const char *text, uint8_t flags, uint32_t *id_out);

/**
 * @brief Replace one visible record after its write succeeds.
 *
 * @param id identifies the record.
 * @param text is non-blank UTF-8 text of at most NOTES_TEXT_MAX_BYTES bytes.
 * @param flags is a combination of NOTES_FLAG_* bits.
 * @return ESP_OK on success; ESP_ERR_NOT_FOUND for an unknown identifier;
 *         invalid/blank text, size and storage errors otherwise.
 */
esp_err_t notes_store_update(uint32_t id, const char *text, uint8_t flags);

/**
 * @brief Delete one visible record.
 *
 * @param id identifies the record.
 * @return ESP_OK on success; ESP_ERR_NOT_FOUND for an unknown identifier;
 *         storage errors otherwise.
 */
esp_err_t notes_store_delete(uint32_t id);

/**
 * @brief Delete every completed visible to-do item, continuing after failures.
 *
 * @param removed receives successful deletions when non-NULL.
 * @param failed receives failed deletions when non-NULL.
 * @return ESP_OK when the pass completes, including partial failures;
 *         ESP_ERR_INVALID_STATE when the store is not initialized.
 */
esp_err_t notes_store_clear_completed(size_t *removed, size_t *failed);

/**
 * @brief Delete completed visible to-dos while polling cancellation.
 *
 * Polls @p cancelled before each deletion; true stops the pass and returns
 * ESP_ERR_INVALID_STATE with counts reported so far.
 *
 * @param removed receives successful deletions when non-NULL.
 * @param failed receives failed deletions when non-NULL.
 * @param cancelled optional cancellation callback.
 * @param context passed to @p cancelled.
 * @return ESP_OK when the pass completes; ESP_ERR_INVALID_STATE when the store
 *         is not initialized or cancellation stopped the pass.
 */
esp_err_t notes_store_clear_completed_ex(size_t *removed, size_t *failed,
        notes_store_cancel_fn_t cancelled, void *context);

/** @brief Number of records currently visible in memory. */
size_t notes_store_count(void);

/**
 * @brief Return whether no further record can be created.
 *
 * True when the visible set is full or hidden valid files already occupy the
 * capacity budget.
 */
bool notes_store_is_full(void);

/** @brief Find one visible record by identifier, or NULL. */
const notes_record_t *notes_store_find(uint32_t id);

/**
 * @brief Write visible identifiers in display order.
 *
 * @param out receives identifiers.
 * @param capacity is the number of slots in @p out.
 * @return Number of identifiers written.
 */
size_t notes_store_sorted_ids(uint32_t *out, size_t capacity);

/** @brief Number of visible completed to-do items. */
size_t notes_store_completed_count(void);

/** @brief Number of unreadable record files found during the last load. */
size_t notes_store_corrupt_count(void);

/** @brief Report whether text is empty or contains only whitespace. */
bool notes_text_is_blank(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* __NOTES_STORE_H__ */
