#include "notes_job.h"

#include "chore_service.h"
#include "notes_store.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <stdatomic.h>
#include <string.h>

#define NOTES_JOB_TEXT_BYTES (NOTES_TEXT_MAX_BYTES + 1U)

typedef struct notes_job_state
{
    SemaphoreHandle_t done_semaphore;
    char text[NOTES_JOB_TEXT_BYTES];
    notes_job_kind_t kind;
    uint32_t id;
    uint32_t created_id;
    uint8_t flags;
    size_t removed;
    size_t failed;
    esp_err_t status;
    atomic_bool done;
    bool active;
    bool ran;
} notes_job_state_t;

static notes_job_state_t s_job;

static void _notes_job_run(const chore_service_cancel_token_t *cancel,
                           void *argument);
static void _notes_job_release(void *argument);

static bool _notes_job_cancel_requested(void *context)
{
    const chore_service_cancel_token_t *cancel = context;
    return cancel != NULL && chore_service_cancel_pending(cancel);
}

static void _notes_job_clear_fields(void)
{
    s_job.text[0] = '\0';
    s_job.kind = NOTES_JOB_KIND_LOAD;
    s_job.id = 0U;
    s_job.created_id = 0U;
    s_job.flags = 0U;
    s_job.removed = 0U;
    s_job.failed = 0U;
    s_job.status = ESP_OK;
    s_job.ran = false;
    atomic_store_explicit(&s_job.done, false, memory_order_relaxed);
}

static esp_err_t _notes_job_submit(notes_job_kind_t kind, uint32_t id,
                                   uint8_t flags, const char *text)
{
    if (s_job.active)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (text != NULL)
    {
        const size_t length = strlen(text);
        if (length > NOTES_TEXT_MAX_BYTES)
        {
            return ESP_ERR_INVALID_SIZE;
        }
        memcpy(s_job.text, text, length + 1U);
    }
    else
    {
        s_job.text[0] = '\0';
    }
    if (s_job.done_semaphore == NULL)
    {
        s_job.done_semaphore = xSemaphoreCreateBinary();
        if (s_job.done_semaphore == NULL)
        {
            return ESP_ERR_NO_MEM;
        }
    }
    while (xSemaphoreTake(s_job.done_semaphore, 0U) == pdTRUE)
    {
    }
    s_job.kind = kind;
    s_job.id = id;
    s_job.created_id = 0U;
    s_job.flags = flags;
    s_job.removed = 0U;
    s_job.failed = 0U;
    s_job.status = ESP_OK;
    s_job.ran = false;
    atomic_store_explicit(&s_job.done, false, memory_order_relaxed);
    s_job.active = true;

    const chore_service_job_t chore =
    {
        .run = _notes_job_run,
        .release = _notes_job_release,
        .arg = &s_job,
    };
    chore_service_handle_t handle;
    const esp_err_t submitted = chore_service_submit(&chore, &handle);
    if (submitted != ESP_OK)
    {
        s_job.active = false;
        _notes_job_clear_fields();
    }
    return submitted;
}

static void _notes_job_run(const chore_service_cancel_token_t *cancel,
                           void *argument)
{
    (void)argument;
    s_job.ran = true;
    s_job.created_id = 0U;
    s_job.removed = 0U;
    s_job.failed = 0U;
    if (chore_service_cancel_pending(cancel))
    {
        s_job.status = ESP_ERR_INVALID_STATE;
        return;
    }

    if (s_job.kind != NOTES_JOB_KIND_LOAD)
    {
        s_job.status = notes_store_init_ex(_notes_job_cancel_requested,
                                           (void *)cancel);
        if (s_job.status != ESP_OK)
        {
            return;
        }
    }
    switch (s_job.kind)
    {
    case NOTES_JOB_KIND_LOAD:
        s_job.status = notes_store_init_ex(_notes_job_cancel_requested,
                                           (void *)cancel);
        break;
    case NOTES_JOB_KIND_CREATE:
    {
        uint32_t created = 0U;
        s_job.status = notes_store_create(s_job.text, s_job.flags, &created);
        s_job.created_id = created;
        break;
    }
    case NOTES_JOB_KIND_UPDATE:
        s_job.status = notes_store_update(s_job.id, s_job.text, s_job.flags);
        break;
    case NOTES_JOB_KIND_DELETE:
        s_job.status = notes_store_delete(s_job.id);
        break;
    case NOTES_JOB_KIND_CLEAR_COMPLETED:
        s_job.status = notes_store_clear_completed_ex(
                           &s_job.removed, &s_job.failed, _notes_job_cancel_requested,
                           (void *)cancel);
        break;
    default:
        s_job.status = ESP_ERR_INVALID_ARG;
        break;
    }
}

static void _notes_job_release(void *argument)
{
    (void)argument;
    if (!s_job.ran)
    {
        s_job.status = ESP_ERR_INVALID_STATE;
        s_job.created_id = 0U;
        s_job.removed = 0U;
        s_job.failed = 0U;
    }
    const SemaphoreHandle_t semaphore = s_job.done_semaphore;
    atomic_store_explicit(&s_job.done, true, memory_order_release);
    if (semaphore != NULL)
    {
        (void)xSemaphoreGive(semaphore);
    }
}

bool notes_job_pending(void)
{
    return s_job.active;
}

esp_err_t notes_job_submit_load(void)
{
    return _notes_job_submit(NOTES_JOB_KIND_LOAD, 0U, 0U, NULL);
}

esp_err_t notes_job_submit_create(const char *text, uint8_t flags)
{
    if (text == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    return _notes_job_submit(NOTES_JOB_KIND_CREATE, 0U, flags, text);
}

esp_err_t notes_job_submit_update(uint32_t id, const char *text, uint8_t flags)
{
    if (text == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    return _notes_job_submit(NOTES_JOB_KIND_UPDATE, id, flags, text);
}

esp_err_t notes_job_submit_delete(uint32_t id)
{
    return _notes_job_submit(NOTES_JOB_KIND_DELETE, id, 0U, NULL);
}

esp_err_t notes_job_submit_clear_completed(void)
{
    return _notes_job_submit(NOTES_JOB_KIND_CLEAR_COMPLETED, 0U, 0U, NULL);
}

esp_err_t notes_job_poll(notes_job_result_t *result)
{
    if (result == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_job.active)
    {
        return ESP_ERR_NOT_FOUND;
    }
    if (!atomic_load_explicit(&s_job.done, memory_order_acquire))
    {
        return ESP_ERR_NOT_FINISHED;
    }
    result->kind = s_job.kind;
    result->status = s_job.status;
    result->created_id = s_job.created_id;
    result->removed = s_job.removed;
    result->failed = s_job.failed;
    s_job.active = false;
    return ESP_OK;
}

esp_err_t notes_job_wait(notes_job_result_t *result)
{
    if (result == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_job.active)
    {
        return ESP_ERR_NOT_FOUND;
    }
    const SemaphoreHandle_t semaphore = s_job.done_semaphore;
    while (!atomic_load_explicit(&s_job.done, memory_order_acquire))
    {
        if (semaphore == NULL)
        {
            break;
        }
        (void)xSemaphoreTake(semaphore, portMAX_DELAY);
    }
    return notes_job_poll(result);
}

void notes_job_deinit(void)
{
    if (s_job.active)
    {
        notes_job_result_t result;
        (void)notes_job_wait(&result);
    }
    if (s_job.done_semaphore != NULL)
    {
        vSemaphoreDelete(s_job.done_semaphore);
        s_job.done_semaphore = NULL;
    }
    s_job.active = false;
    _notes_job_clear_fields();
}
