#ifndef __NOTES_JOB_H__
#define __NOTES_JOB_H__

#include "esp_err.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Background storage operation executed by the chore worker. */
typedef enum notes_job_kind
{
    NOTES_JOB_KIND_LOAD = 0,       /**< Initialize the store from app_storage. */
    NOTES_JOB_KIND_CREATE = 1,     /**< Persist and add a new record. */
    NOTES_JOB_KIND_UPDATE = 2,     /**< Persist and replace an existing record. */
    NOTES_JOB_KIND_DELETE = 3,     /**< Remove a visible record. */
    NOTES_JOB_KIND_CLEAR_COMPLETED = 4, /**< Remove all completed records. */
} notes_job_kind_t;

/** @brief Completed notes job result copied to the UI worker. */
typedef struct notes_job_result
{
    notes_job_kind_t kind; /**< Operation that completed. */
    esp_err_t status;      /**< Store result for the operation. */
    uint32_t created_id;   /**< New identifier for a successful create. */
    size_t removed;        /**< Successful deletions for clear-completed. */
    size_t failed;         /**< Failed deletions for clear-completed. */
} notes_job_result_t;

/** @brief Report whether one submitted job is still unconsumed. */
bool notes_job_pending(void);

/**
 * @brief Submit a store initialization on the chore worker.
 *
 * @return ESP_OK when submitted; ESP_ERR_INVALID_STATE when another job is
 *         pending; ESP_ERR_NO_MEM when the completion semaphore cannot be created;
 *         otherwise a chore submission error.
 */
esp_err_t notes_job_submit_load(void);

/**
 * @brief Submit a record creation on the chore worker.
 *
 * The text is copied before returning so the caller may release or reuse its
 * buffer immediately. Validation errors are reported through the job result.
 *
 * @param text is the UTF-8 record text.
 * @param flags is the normalized record flags.
 * @return ESP_OK when submitted; ESP_ERR_INVALID_ARG for a NULL text;
 *         ESP_ERR_INVALID_SIZE when text exceeds NOTES_TEXT_MAX_BYTES;
 *         ESP_ERR_INVALID_STATE when another job is pending; otherwise a submission
 *         error.
 */
esp_err_t notes_job_submit_create(const char *text, uint8_t flags);

/**
 * @brief Submit a record update on the chore worker.
 *
 * @param id identifies the record to replace.
 * @param text is the replacement UTF-8 text.
 * @param flags is the replacement flags.
 * @return As notes_job_submit_create().
 */
esp_err_t notes_job_submit_update(uint32_t id, const char *text,
                                  uint8_t flags);

/**
 * @brief Submit a record deletion on the chore worker.
 *
 * @param id identifies the record to remove.
 * @return ESP_OK when submitted; ESP_ERR_INVALID_STATE when another job is
 *         pending; otherwise a submission error.
 */
esp_err_t notes_job_submit_delete(uint32_t id);

/**
 * @brief Submit completed-record cleanup on the chore worker.
 *
 * @return ESP_OK when submitted; ESP_ERR_INVALID_STATE when another job is
 *         pending; otherwise a submission error.
 */
esp_err_t notes_job_submit_clear_completed(void);

/**
 * @brief Poll and consume a completed job result on the UI worker.
 *
 * @param result receives the completed result when ESP_OK.
 * @return ESP_OK after consuming the result; ESP_ERR_NOT_FINISHED while the
 *         worker is still running; ESP_ERR_NOT_FOUND when no job is pending;
 *         ESP_ERR_INVALID_ARG when result is NULL.
 */
esp_err_t notes_job_poll(notes_job_result_t *result);

/**
 * @brief Wait for and consume the pending job result.
 *
 * Blocks the caller until the pending chore worker job finishes. Call only
 * from the UI worker during a bounded save/load flush, never from the chore
 * worker itself.
 *
 * @param result receives the completed result when ESP_OK.
 * @return ESP_OK after consuming the result; ESP_ERR_NOT_FOUND when no job is
 *         pending; ESP_ERR_INVALID_ARG when result is NULL.
 */
esp_err_t notes_job_wait(notes_job_result_t *result);

/**
 * @brief Drain any pending job, release the completion semaphore and clear state.
 *
 * Call only from the UI worker during shutdown or test teardown after the
 * chore worker no longer accepts notes jobs.
 */
void notes_job_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __NOTES_JOB_H__ */
