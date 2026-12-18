#include "notes_store.h"

#include "app_storage.h"

#include <assert.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char s_base[256];
static char s_root[280];

static void _remove_tree(const char *path)
{
    DIR *directory = opendir(path);
    if (directory != NULL)
    {
        struct dirent *entry = NULL;
        while ((entry = readdir(directory)) != NULL)
        {
            if (strcmp(entry->d_name, ".") == 0 ||
                    strcmp(entry->d_name, "..") == 0)
            {
                continue;
            }
            char child[512];
            const int written = snprintf(child, sizeof(child), "%s/%s", path,
                                         entry->d_name);
            assert(written > 0 && (size_t)written < sizeof(child));
            struct stat status;
            if (lstat(child, &status) == 0 && S_ISDIR(status.st_mode))
            {
                _remove_tree(child);
            }
            else
            {
                assert(unlink(child) == 0);
            }
        }
        closedir(directory);
        assert(rmdir(path) == 0);
    }
    else
    {
        assert(rmdir(path) == 0);
    }
}

static void _start_store(void)
{
    char pattern[] = "/tmp/mt-notes-store-XXXXXX";
    char *created = mkdtemp(pattern);
    assert(created != NULL);
    assert(strlen(created) < sizeof(s_base));
    strcpy(s_base, created);
    const int written = snprintf(s_root, sizeof(s_root), "%s/apps", s_base);
    assert(written > 0 && (size_t)written < sizeof(s_root));
    assert(app_storage_init(s_root) == ESP_OK);
    assert(notes_store_init() == ESP_OK);
}

static void _finish_store(void)
{
    notes_store_deinit();
    assert(app_storage_deinit() == ESP_OK);
    _remove_tree(s_base);
}

static void _write_seed_record(uint32_t id, const char *text)
{
    const size_t text_len = strlen(text);
    uint8_t payload[4U + 32U];
    assert(text_len > 0U && text_len <= 32U);
    payload[0] = 1U;
    payload[1] = 0U;
    payload[2] = (uint8_t)(text_len & 0xFFU);
    payload[3] = (uint8_t)((text_len >> 8) & 0xFFU);
    memcpy(payload + 4U, text, text_len);
    char key[16];
    const int written = snprintf(key, sizeof(key), "%08x", (unsigned)id);
    assert(written > 0 && (size_t)written < sizeof(key));
    assert(app_storage_write("notes", key, payload, 4U + text_len) ==
           ESP_OK);
}

static void _test_crud_and_reload(void)
{
    _start_store();
    uint32_t first = 0U;
    uint32_t second = 0U;
    assert(notes_store_create("第一行\n第二行",
                              NOTES_FLAG_TODO | NOTES_FLAG_DONE |
                              NOTES_FLAG_PINNED, &first) == ESP_OK);
    assert(first == 1U);
    const notes_record_t *record = notes_store_find(first);
    assert(record != NULL && strcmp(record->text, "第一行\n第二行") == 0);
    assert(record->flags == (NOTES_FLAG_TODO | NOTES_FLAG_DONE |
                             NOTES_FLAG_PINNED));

    assert(notes_store_create("普通笔记", NOTES_FLAG_DONE, &second) == ESP_OK);
    assert(second == 2U);
    record = notes_store_find(second);
    assert(record != NULL && record->flags == 0U);
    assert(notes_store_count() == 2U);

    assert(notes_store_update(first, "修改后的待办",
                              NOTES_FLAG_TODO | NOTES_FLAG_PINNED) == ESP_OK);
    record = notes_store_find(first);
    assert(record != NULL && strcmp(record->text, "修改后的待办") == 0);
    assert(record->flags == (NOTES_FLAG_TODO | NOTES_FLAG_PINNED));

    notes_store_deinit();
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == 2U);
    record = notes_store_find(first);
    assert(record != NULL && strcmp(record->text, "修改后的待办") == 0);
    assert(record->flags == (NOTES_FLAG_TODO | NOTES_FLAG_PINNED));
    record = notes_store_find(second);
    assert(record != NULL && strcmp(record->text, "普通笔记") == 0);
    assert(record->flags == 0U);

    assert(notes_store_delete(first) == ESP_OK);
    assert(notes_store_delete(first) == ESP_ERR_NOT_FOUND);
    notes_store_deinit();
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == 1U);
    assert(notes_store_find(first) == NULL);
    assert(notes_store_find(second) != NULL);
    assert(notes_store_corrupt_count() == 0U);
    _finish_store();
}

static void _test_validation_limits_and_full(void)
{
    _start_store();
    uint32_t id = 0U;
    assert(notes_store_create("", 0U, &id) == ESP_ERR_INVALID_ARG);
    assert(notes_store_create("x", 0x08U, &id) == ESP_ERR_INVALID_ARG);
    assert(notes_store_create("\xC0\xAF", 0U, &id) == ESP_ERR_INVALID_ARG);
    assert(notes_store_create(" \t\r\n", 0U, &id) ==
           ESP_ERR_INVALID_ARG);
    assert(notes_store_create("\xE3\x80\x80\n", 0U, &id) ==
           ESP_ERR_INVALID_ARG);

    char *long_text = malloc(2050U);
    assert(long_text != NULL);
    memset(long_text, 'a', 2049U);
    long_text[2048] = '\0';
    assert(notes_store_create(long_text, 0U, &id) == ESP_OK);
    assert(id == 1U);
    const notes_record_t *record = notes_store_find(id);
    assert(record != NULL && record->text_len == 2048U);
    assert(memcmp(record->text, long_text, 2048U) == 0);
    long_text[2048] = 'a';
    long_text[2049] = '\0';
    assert(notes_store_create(long_text, 0U, &id) == ESP_ERR_INVALID_SIZE);
    free(long_text);

    for (uint32_t index = 2U; index <= NOTES_MAX_ITEMS; ++index)
    {
        assert(notes_store_create("项", 0U, &id) == ESP_OK);
        assert(id == index);
    }
    assert(notes_store_count() == NOTES_MAX_ITEMS);
    assert(notes_store_is_full());
    assert(notes_store_create("溢出", 0U, &id) == ESP_ERR_NO_MEM);
    assert(notes_store_delete(NOTES_MAX_ITEMS) == ESP_OK);
    assert(!notes_store_is_full());
    assert(notes_store_create("复用最大编号", 0U, &id) == ESP_OK);
    assert(id == NOTES_MAX_ITEMS);
    _finish_store();
}

static void _test_sorting_and_partial_clear(void)
{
    _start_store();
    uint32_t id = 0U;
    assert(notes_store_create("普通笔记", 0U, &id) == ESP_OK &&
           id == 1U);
    assert(notes_store_create("未完成 A", NOTES_FLAG_TODO, &id) == ESP_OK &&
           id == 2U);
    assert(notes_store_create("已完成 A",
                              NOTES_FLAG_TODO | NOTES_FLAG_DONE,
                              &id) == ESP_OK && id == 3U);
    assert(notes_store_create("未完成 B", NOTES_FLAG_TODO, &id) == ESP_OK &&
           id == 4U);
    assert(notes_store_create("置顶笔记", NOTES_FLAG_PINNED, &id) == ESP_OK &&
           id == 5U);
    assert(notes_store_create("置顶已完成",
                              NOTES_FLAG_PINNED | NOTES_FLAG_TODO |
                              NOTES_FLAG_DONE, &id) == ESP_OK && id == 6U);
    assert(notes_store_create("置顶未完成",
                              NOTES_FLAG_PINNED | NOTES_FLAG_TODO,
                              &id) == ESP_OK && id == 7U);

    uint32_t ordered[NOTES_MAX_ITEMS];
    const uint32_t expected[] = {7U, 6U, 5U, 4U, 2U, 1U, 3U};
    assert(notes_store_sorted_ids(ordered, NOTES_MAX_ITEMS) == 7U);
    assert(memcmp(ordered, expected, sizeof(expected)) == 0);
    uint32_t partial[3];
    assert(notes_store_sorted_ids(partial, 3U) == 3U);
    assert(partial[0] == 7U && partial[1] == 6U && partial[2] == 5U);
    assert(notes_store_completed_count() == 2U);

    char stalled[320];
    const int written = snprintf(stalled, sizeof(stalled), "%s/notes/00000003",
                                 s_root);
    assert(written > 0 && (size_t)written < sizeof(stalled));
    assert(unlink(stalled) == 0);
    assert(mkdir(stalled, 0755) == 0);

    size_t removed = 0U;
    size_t failed = 0U;
    assert(notes_store_clear_completed(&removed, &failed) == ESP_OK);
    assert(removed == 1U && failed == 1U);
    assert(notes_store_find(6U) == NULL);
    assert(notes_store_find(3U) != NULL);
    assert(notes_store_completed_count() == 1U);
    const uint32_t after[] = {7U, 5U, 4U, 2U, 1U, 3U};
    assert(notes_store_sorted_ids(ordered, NOTES_MAX_ITEMS) == 6U);
    assert(memcmp(ordered, after, sizeof(after)) == 0);
    _finish_store();
}

static void _test_corrupt_files(void)
{
    _start_store();
    uint32_t id = 0U;
    assert(notes_store_create("正常项", 0U, &id) == ESP_OK);
    const uint8_t bad_version[] = {2U, 0U, 1U, 0U, 'a'};
    const uint8_t with_nul[] = {1U, 0U, 2U, 0U, 0U, 'a'};
    const uint8_t invalid_utf8[] = {1U, 0U, 2U, 0U, 0xC0U, 0xAFU};
    assert(app_storage_write("notes", "00000010", bad_version,
                             sizeof(bad_version)) == ESP_OK);
    assert(app_storage_write("notes", "00000011", with_nul,
                             sizeof(with_nul)) == ESP_OK);
    assert(app_storage_write("notes", "00000012", invalid_utf8,
                             sizeof(invalid_utf8)) == ESP_OK);
    assert(app_storage_write("notes", "00000000", bad_version,
                             sizeof(bad_version)) == ESP_OK);
    assert(app_storage_write("notes", "notakey", bad_version,
                             sizeof(bad_version)) == ESP_OK);
    notes_store_deinit();
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == 1U);
    assert(notes_store_corrupt_count() == 3U);
    assert(notes_store_find(id) != NULL);

    uint32_t created = 0U;
    assert(notes_store_create("新增项", 0U, &created) == ESP_OK);
    assert(created == 0x13U);
    assert(notes_store_count() == 2U);
    assert(notes_store_corrupt_count() == 3U);
    uint8_t corrupt[16];
    size_t corrupt_length = 0U;
    assert(app_storage_read("notes", "00000010", corrupt, sizeof(corrupt),
                            &corrupt_length) == ESP_OK);
    assert(corrupt_length == sizeof(bad_version));
    assert(memcmp(corrupt, bad_version, sizeof(bad_version)) == 0);
    _finish_store();
}

static bool _cancel_always(void *context)
{
    (void)context;
    return true;
}

static void _test_blank_record_and_cancel(void)
{
    _start_store();
    const uint8_t blank_payload[] = {1U, 0U, 2U, 0U, ' ', '\n'};
    assert(app_storage_write("notes", "00000020", blank_payload,
                             sizeof(blank_payload)) == ESP_OK);
    notes_store_deinit();
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == 0U);
    assert(notes_store_corrupt_count() == 1U);
    uint32_t completed_id = 0U;
    assert(notes_store_create("已完成项",
                              NOTES_FLAG_TODO | NOTES_FLAG_DONE,
                              &completed_id) == ESP_OK);
    size_t removed = 1U;
    size_t failed = 1U;
    assert(notes_store_clear_completed_ex(&removed, &failed,
                                          _cancel_always, NULL) ==
           ESP_ERR_INVALID_STATE);
    assert(removed == 0U && failed == 0U);
    assert(notes_store_find(completed_id) != NULL);
    assert(notes_store_count() == 1U);
    _finish_store();

    char pattern[] = "/tmp/mt-notes-store-XXXXXX";
    char *created = mkdtemp(pattern);
    assert(created != NULL && strlen(created) < sizeof(s_base));
    strcpy(s_base, created);
    const int written = snprintf(s_root, sizeof(s_root), "%s/apps", s_base);
    assert(written > 0 && (size_t)written < sizeof(s_root));
    assert(app_storage_init(s_root) == ESP_OK);
    _write_seed_record(1U, "取消测试");
    assert(notes_store_init_ex(_cancel_always, NULL) ==
           ESP_ERR_INVALID_STATE);
    assert(!notes_store_is_initialized());
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == 1U);
    assert(notes_store_find(1U) != NULL);
    _finish_store();
}

static void _test_corrupt_id_is_not_reused(void)
{
    _start_store();
    const uint8_t bad_version[] = {2U, 0U, 1U, 0U, 'a'};
    assert(app_storage_write("notes", "00000001", bad_version,
                             sizeof(bad_version)) == ESP_OK);
    notes_store_deinit();
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == 0U);
    assert(notes_store_corrupt_count() == 1U);

    uint32_t id = 0U;
    assert(notes_store_create("新项", 0U, &id) == ESP_OK);
    assert(id == 2U);
    assert(notes_store_count() == 1U);
    assert(notes_store_corrupt_count() == 1U);
    uint8_t corrupt[16];
    size_t corrupt_length = 0U;
    assert(app_storage_read("notes", "00000001", corrupt, sizeof(corrupt),
                            &corrupt_length) == ESP_OK);
    assert(corrupt_length == sizeof(bad_version));
    assert(memcmp(corrupt, bad_version, sizeof(bad_version)) == 0);
    _finish_store();
}

static void _test_hidden_valid_capacity(void)
{
    _start_store();
    for (uint32_t id = 1U; id <= NOTES_MAX_ITEMS + 1U; ++id)
    {
        _write_seed_record(id, "项");
    }
    notes_store_deinit();
    assert(notes_store_init() == ESP_OK);
    assert(notes_store_count() == NOTES_MAX_ITEMS);
    assert(notes_store_find(1U) == NULL);
    assert(notes_store_find(2U) != NULL);
    assert(notes_store_find(NOTES_MAX_ITEMS + 1U) != NULL);
    assert(notes_store_is_full());
    uint32_t id = 0U;
    assert(notes_store_create("溢出", 0U, &id) == ESP_ERR_NO_MEM);
    assert(notes_store_delete(2U) == ESP_OK);
    assert(notes_store_is_full());
    assert(notes_store_create("仍满", 0U, &id) == ESP_ERR_NO_MEM);
    assert(notes_store_delete(3U) == ESP_OK);
    assert(!notes_store_is_full());
    assert(notes_store_create("新项", 0U, &id) == ESP_OK);
    assert(id == NOTES_MAX_ITEMS + 2U);
    assert(notes_store_count() == NOTES_MAX_ITEMS - 1U);
    assert(notes_store_is_full());
    assert(notes_store_find(1U) == NULL);
    _finish_store();
}

int main(void)
{
    _test_crud_and_reload();
    _test_validation_limits_and_full();
    _test_sorting_and_partial_clear();
    _test_corrupt_files();
    _test_blank_record_and_cancel();
    _test_corrupt_id_is_not_reused();
    _test_hidden_valid_capacity();
    puts("notes_store tests passed");
    return 0;
}
