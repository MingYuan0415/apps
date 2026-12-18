#include "notes_job.h"

#include "chore_service.h"
#include "notes_store.h"

#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

static chore_service_job_t s_pending_job;
static bool s_has_pending_job;
static bool s_submit_async;
static pthread_t s_worker;
static esp_err_t s_submit_result;
static unsigned s_submit_count;

static bool s_cancel_requested;
static esp_err_t s_store_init_result;
static esp_err_t s_store_create_result;
static esp_err_t s_store_update_result;
static esp_err_t s_store_delete_result;
static esp_err_t s_store_clear_result;
static unsigned s_store_init_calls;
static unsigned s_store_create_calls;
static unsigned s_store_update_calls;
static unsigned s_store_delete_calls;
static unsigned s_store_clear_calls;
static uint32_t s_next_id;
static uint32_t s_created_id_seen;
static uint32_t s_update_id_seen;
static uint32_t s_delete_id_seen;
static uint8_t s_create_flags_seen;
static uint8_t s_update_flags_seen;
static size_t s_clear_removed;
static size_t s_clear_failed;
static char s_create_text_seen[NOTES_TEXT_MAX_BYTES + 1U];
static char s_update_text_seen[NOTES_TEXT_MAX_BYTES + 1U];

static const atomic_bool s_not_cancelled = false;
static const chore_service_cancel_token_t s_token =
{
    .requested = &s_not_cancelled,
};

void _test_reset(void)
{
    memset(&s_pending_job, 0, sizeof(s_pending_job));
    s_has_pending_job = false;
    s_submit_async = false;
    s_submit_result = ESP_OK;
    s_submit_count = 0U;
    s_cancel_requested = false;
    s_store_init_result = ESP_OK;
    s_store_create_result = ESP_OK;
    s_store_update_result = ESP_OK;
    s_store_delete_result = ESP_OK;
    s_store_clear_result = ESP_OK;
    s_store_init_calls = 0U;
    s_store_create_calls = 0U;
    s_store_update_calls = 0U;
    s_store_delete_calls = 0U;
    s_store_clear_calls = 0U;
    s_next_id = 1U;
    s_created_id_seen = 0U;
    s_update_id_seen = 0U;
    s_delete_id_seen = 0U;
    s_create_flags_seen = 0U;
    s_update_flags_seen = 0U;
    s_clear_removed = 0U;
    s_clear_failed = 0U;
    s_create_text_seen[0] = '\0';
    s_update_text_seen[0] = '\0';
}

static void *_async_worker(void *argument)
{
    (void)argument;
    usleep(1000U);
    const chore_service_job_t job = s_pending_job;
    job.run(&s_token, job.arg);
    if (job.release != NULL)
    {
        job.release(job.arg);
    }
    return NULL;
}

esp_err_t chore_service_submit(const chore_service_job_t *job,
                               chore_service_handle_t *handle)
{
    assert(job != NULL && job->run != NULL && handle != NULL);
    ++s_submit_count;
    memset(handle, 0, sizeof(*handle));
    if (s_submit_result != ESP_OK)
    {
        return s_submit_result;
    }
    assert(!s_has_pending_job);
    s_pending_job = *job;
    s_has_pending_job = true;
    handle->slot = 1U;
    handle->generation = 1U;
    if (s_submit_async)
    {
        assert(pthread_create(&s_worker, NULL, _async_worker, NULL) == 0);
    }
    return ESP_OK;
}

bool chore_service_cancel_pending(
    const chore_service_cancel_token_t *cancel)
{
    (void)cancel;
    return s_cancel_requested;
}

esp_err_t notes_store_init(void)
{
    ++s_store_init_calls;
    return s_store_init_result;
}

esp_err_t notes_store_init_ex(notes_store_cancel_fn_t cancelled,
                              void *context)
{
    (void)cancelled;
    (void)context;
    return notes_store_init();
}

esp_err_t notes_store_create(const char *text, uint8_t flags, uint32_t *id_out)
{
    ++s_store_create_calls;
    assert(text != NULL && strlen(text) <= NOTES_TEXT_MAX_BYTES);
    strcpy(s_create_text_seen, text);
    s_create_flags_seen = flags;
    if (s_store_create_result == ESP_OK)
    {
        *id_out = s_next_id++;
    }
    return s_store_create_result;
}

esp_err_t notes_store_update(uint32_t id, const char *text, uint8_t flags)
{
    ++s_store_update_calls;
    assert(text != NULL && strlen(text) <= NOTES_TEXT_MAX_BYTES);
    s_update_id_seen = id;
    strcpy(s_update_text_seen, text);
    s_update_flags_seen = flags;
    return s_store_update_result;
}

esp_err_t notes_store_delete(uint32_t id)
{
    ++s_store_delete_calls;
    s_delete_id_seen = id;
    return s_store_delete_result;
}

esp_err_t notes_store_clear_completed(size_t *removed, size_t *failed)
{
    ++s_store_clear_calls;
    if (removed != NULL)
    {
        *removed = s_clear_removed;
    }
    if (failed != NULL)
    {
        *failed = s_clear_failed;
    }
    return s_store_clear_result;
}

esp_err_t notes_store_clear_completed_ex(size_t *removed, size_t *failed,
        notes_store_cancel_fn_t cancelled,
        void *context)
{
    (void)cancelled;
    (void)context;
    return notes_store_clear_completed(removed, failed);
}

static void _run_job(void)
{
    assert(s_has_pending_job);
    const chore_service_job_t job = s_pending_job;
    s_pending_job.run = NULL;
    s_has_pending_job = false;
    job.run(&s_token, job.arg);
    if (job.release != NULL)
    {
        job.release(job.arg);
    }
}

static void _test_submit_and_poll(void)
{
    _test_reset();
    notes_job_result_t result = {0};
    assert(notes_job_poll(&result) == ESP_ERR_NOT_FOUND);
    assert(notes_job_pending() == false);

    assert(notes_job_submit_create("第一行\n第二行", NOTES_FLAG_TODO) ==
           ESP_OK);
    assert(s_submit_count == 1U);
    assert(s_store_create_calls == 0U);
    assert(notes_job_pending() == true);
    assert(notes_job_poll(&result) == ESP_ERR_NOT_FINISHED);
    assert(notes_job_submit_update(1U, "x", 0U) == ESP_ERR_INVALID_STATE);
    _run_job();
    assert(s_store_create_calls == 1U);
    assert(strcmp(s_create_text_seen, "第一行\n第二行") == 0);
    assert(s_create_flags_seen == NOTES_FLAG_TODO);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_CREATE);
    assert(result.status == ESP_OK);
    assert(result.created_id == 1U);
    assert(notes_job_pending() == false);

    assert(notes_job_submit_update(7U, "更新文本", NOTES_FLAG_PINNED) ==
           ESP_OK);
    assert(s_store_update_calls == 0U);
    _run_job();
    assert(s_store_update_calls == 1U);
    assert(s_update_id_seen == 7U);
    assert(strcmp(s_update_text_seen, "更新文本") == 0);
    assert(s_update_flags_seen == NOTES_FLAG_PINNED);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_UPDATE);
    assert(result.status == ESP_OK);

    assert(notes_job_submit_delete(9U) == ESP_OK);
    _run_job();
    assert(s_store_delete_calls == 1U && s_delete_id_seen == 9U);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_DELETE);

    s_clear_removed = 2U;
    s_clear_failed = 1U;
    assert(notes_job_submit_clear_completed() == ESP_OK);
    _run_job();
    assert(s_store_clear_calls == 1U);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_CLEAR_COMPLETED);
    assert(result.removed == 2U && result.failed == 1U);

    s_store_init_calls = 0U;
    assert(notes_job_submit_load() == ESP_OK);
    _run_job();
    assert(s_store_init_calls == 1U);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_LOAD);
    assert(result.status == ESP_OK);

    char overlong[NOTES_TEXT_MAX_BYTES + 2U];
    memset(overlong, 'a', NOTES_TEXT_MAX_BYTES + 1U);
    overlong[NOTES_TEXT_MAX_BYTES + 1U] = '\0';
    assert(notes_job_submit_create(overlong, 0U) == ESP_ERR_INVALID_SIZE);
    assert(notes_job_submit_create(NULL, 0U) == ESP_ERR_INVALID_ARG);
}

static void _test_cancel_release_and_submit_failure(void)
{
    _test_reset();
    notes_job_result_t result = {0};
    s_cancel_requested = true;
    assert(notes_job_submit_load() == ESP_OK);
    _run_job();
    assert(s_store_init_calls == 0U);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_LOAD);
    assert(result.status == ESP_ERR_INVALID_STATE);
    s_cancel_requested = false;
    s_store_init_result = ESP_ERR_NOT_FOUND;
    assert(notes_job_submit_load() == ESP_OK);
    assert(s_has_pending_job);
    const chore_service_job_t job = s_pending_job;
    job.release(job.arg);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_LOAD);
    assert(result.status == ESP_ERR_INVALID_STATE);

    s_submit_result = ESP_ERR_NO_MEM;
    assert(notes_job_submit_delete(1U) == ESP_ERR_NO_MEM);
    assert(notes_job_pending() == false);

    _test_reset();
    s_store_init_result = ESP_ERR_NOT_FOUND;
    assert(notes_job_submit_create("初始化失败", 0U) == ESP_OK);
    _run_job();
    assert(s_store_init_calls == 1U);
    assert(s_store_create_calls == 0U);
    assert(notes_job_poll(&result) == ESP_OK);
    assert(result.kind == NOTES_JOB_KIND_CREATE);
    assert(result.status == ESP_ERR_NOT_FOUND);
}

static void _test_wait_for_worker(void)
{
    _test_reset();
    s_submit_async = true;
    notes_job_result_t result = {0};
    assert(notes_job_submit_create("异步保存", NOTES_FLAG_TODO) == ESP_OK);
    assert(notes_job_pending() == true);
    assert(notes_job_wait(&result) == ESP_OK);
    assert(pthread_join(s_worker, NULL) == 0);
    assert(result.kind == NOTES_JOB_KIND_CREATE);
    assert(result.status == ESP_OK);
    assert(result.created_id == 1U);
    assert(s_store_create_calls == 1U);
    assert(notes_job_pending() == false);
    assert(notes_job_wait(&result) == ESP_ERR_NOT_FOUND);
}

int main(void)
{
    _test_submit_and_poll();
    _test_cancel_release_and_submit_failure();
    _test_wait_for_worker();
    notes_job_deinit();
    assert(notes_job_pending() == false);
    return 0;
}
