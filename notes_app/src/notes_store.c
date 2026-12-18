#include "notes_store.h"

#include "app_storage.h"

#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NOTES_APP_ID "notes"
#define NOTES_KEY_BYTES 8U
#define NOTES_PAYLOAD_HEADER_BYTES 4U
#define NOTES_RECORD_OVERHEAD (sizeof(notes_record_t) + 1U)
#define NOTES_PAYLOAD_MAX_BYTES (NOTES_PAYLOAD_HEADER_BYTES + NOTES_TEXT_MAX_BYTES)
#define NOTES_KNOWN_FLAGS \
    (NOTES_FLAG_TODO | NOTES_FLAG_DONE | NOTES_FLAG_PINNED)

static notes_record_t *s_records[NOTES_MAX_ITEMS];
static size_t s_count;
static size_t s_total_valid;
static size_t s_corrupt_count;
static uint32_t *s_used_ids;
static size_t s_used_count;
static size_t s_used_capacity;
static esp_err_t s_load_error;
static atomic_bool s_initialized = ATOMIC_VAR_INIT(false);

static uint8_t _notes_normalize_flags(uint8_t flags)
{
    flags &= NOTES_KNOWN_FLAGS;
    if ((flags & NOTES_FLAG_TODO) == 0U)
    {
        flags &= (uint8_t)~NOTES_FLAG_DONE;
    }
    return flags;
}

static bool _notes_utf8_valid(const uint8_t *text, size_t length)
{
    size_t index = 0U;
    while (index < length)
    {
        const uint8_t lead = text[index++];
        size_t continuation = 0U;
        uint32_t codepoint = 0U;
        uint32_t minimum = 0U;
        if (lead < 0x80U)
        {
            if (lead == 0U)
            {
                return false;
            }
            continue;
        }
        else if ((lead & 0xE0U) == 0xC0U)
        {
            continuation = 1U;
            codepoint = lead & 0x1FU;
            minimum = 0x80U;
        }
        else if ((lead & 0xF0U) == 0xE0U)
        {
            continuation = 2U;
            codepoint = lead & 0x0FU;
            minimum = 0x800U;
        }
        else if ((lead & 0xF8U) == 0xF0U)
        {
            continuation = 3U;
            codepoint = lead & 0x07U;
            minimum = 0x10000U;
        }
        else
        {
            return false;
        }
        if (length - index < continuation)
        {
            return false;
        }
        for (size_t offset = 0U; offset < continuation; ++offset)
        {
            const uint8_t next = text[index++];
            if ((next & 0xC0U) != 0x80U)
            {
                return false;
            }
            codepoint = (codepoint << 6) | (uint32_t)(next & 0x3FU);
        }
        if (codepoint < minimum || codepoint > 0x10FFFFU ||
                (codepoint >= 0xD800U && codepoint <= 0xDFFFU))
        {
            return false;
        }
    }
    return true;
}

static bool _notes_key_valid(const char *key)
{
    if (key == NULL || strlen(key) != NOTES_KEY_BYTES)
    {
        return false;
    }
    for (size_t index = 0U; index < NOTES_KEY_BYTES; ++index)
    {
        const char ch = key[index];
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')))
        {
            return false;
        }
    }
    return strcmp(key, "00000000") != 0;
}

static bool _notes_key_parse(const char *key, uint32_t *id)
{
    if (!_notes_key_valid(key))
    {
        return false;
    }
    uint32_t value = 0U;
    for (size_t index = 0U; index < NOTES_KEY_BYTES; ++index)
    {
        const char ch = key[index];
        const uint32_t nibble = ch <= '9' ?
                                (uint32_t)(ch - '0') :
                                (uint32_t)(ch - 'a' + 10);
        value = (value << 4) | nibble;
    }
    *id = value;
    return true;
}

static void _notes_key_format(uint32_t id, char key[NOTES_KEY_BYTES + 1U])
{
    (void)snprintf(key, NOTES_KEY_BYTES + 1U, "%08x", (unsigned)id);
}

static notes_record_t *_notes_record_alloc(uint32_t id, const char *text,
        size_t text_len, uint8_t flags)
{
    const size_t bytes = NOTES_RECORD_OVERHEAD + text_len;
    notes_record_t *record = malloc(bytes);
    if (record == NULL)
    {
        return NULL;
    }
    record->id = id;
    record->flags = _notes_normalize_flags(flags);
    record->text_len = (uint16_t)text_len;
    memcpy(record->text, text, text_len);
    record->text[text_len] = '\0';
    return record;
}

static bool _notes_text_bytes_blank(const uint8_t *text, size_t length)
{
    size_t index = 0U;
    while (index < length)
    {
        const uint8_t ch = text[index];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
                ch == '\f' || ch == '\v')
        {
            ++index;
            continue;
        }
        if (length - index >= 2U && ch == 0xC2U && text[index + 1U] == 0xA0U)
        {
            index += 2U;
            continue;
        }
        if (length - index >= 3U && ch == 0xE3U && text[index + 1U] == 0x80U &&
                text[index + 2U] == 0x80U)
        {
            index += 3U;
            continue;
        }
        return false;
    }
    return true;
}

bool notes_text_is_blank(const char *text)
{
    return text == NULL ||
           _notes_text_bytes_blank((const uint8_t *)text, strlen(text));
}

static bool _notes_used_contains(uint32_t id)
{
    for (size_t index = 0U; index < s_used_count; ++index)
    {
        if (s_used_ids[index] == id)
        {
            return true;
        }
    }
    return false;
}

static esp_err_t _notes_used_add(uint32_t id)
{
    if (_notes_used_contains(id))
    {
        return ESP_OK;
    }
    if (s_used_count >= NOTES_STORE_MAX_USED_IDS)
    {
        return ESP_ERR_NO_MEM;
    }
    if (s_used_count == s_used_capacity)
    {
        const size_t capacity = s_used_capacity == 0U ?
                                8U : s_used_capacity * 2U;
        if (capacity < s_used_capacity ||
                capacity > SIZE_MAX / sizeof(uint32_t))
        {
            return ESP_ERR_NO_MEM;
        }
        uint32_t *resized = realloc(s_used_ids,
                                    capacity * sizeof(uint32_t));
        if (resized == NULL)
        {
            return ESP_ERR_NO_MEM;
        }
        s_used_ids = resized;
        s_used_capacity = capacity;
    }
    s_used_ids[s_used_count++] = id;
    return ESP_OK;
}

static void _notes_used_remove(uint32_t id)
{
    for (size_t index = 0U; index < s_used_count; ++index)
    {
        if (s_used_ids[index] == id)
        {
            s_used_ids[index] = s_used_ids[s_used_count - 1U];
            --s_used_count;
            return;
        }
    }
}

static void _notes_store_clear_memory(void)
{
    for (size_t index = 0U; index < s_count; ++index)
    {
        free(s_records[index]);
        s_records[index] = NULL;
    }
    s_count = 0U;
    s_total_valid = 0U;
    s_corrupt_count = 0U;
    free(s_used_ids);
    s_used_ids = NULL;
    s_used_count = 0U;
    s_used_capacity = 0U;
}

static uint8_t *_notes_payload_build(const char *text, size_t text_len,
                                     uint8_t flags, size_t *payload_len)
{
    const size_t total = NOTES_PAYLOAD_HEADER_BYTES + text_len;
    uint8_t *payload = malloc(total);
    if (payload == NULL)
    {
        return NULL;
    }
    payload[0] = 1U;
    payload[1] = _notes_normalize_flags(flags);
    payload[2] = (uint8_t)(text_len & 0xFFU);
    payload[3] = (uint8_t)((text_len >> 8) & 0xFFU);
    memcpy(&payload[NOTES_PAYLOAD_HEADER_BYTES], text, text_len);
    *payload_len = total;
    return payload;
}

static esp_err_t _notes_text_validate(const char *text, size_t *length)
{
    if (text == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    const size_t text_len = strlen(text);
    if (text_len == 0U)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (text_len > NOTES_TEXT_MAX_BYTES)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    if (_notes_text_bytes_blank((const uint8_t *)text, text_len))
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!_notes_utf8_valid((const uint8_t *)text, text_len))
    {
        return ESP_ERR_INVALID_ARG;
    }
    *length = text_len;
    return ESP_OK;
}

static esp_err_t _notes_flags_validate(uint8_t flags)
{
    return (flags & (uint8_t)~NOTES_KNOWN_FLAGS) == 0U ?
           ESP_OK : ESP_ERR_INVALID_ARG;
}

static esp_err_t _notes_record_decode(const uint8_t *payload, size_t payload_len,
                                      uint32_t id, notes_record_t **record_out)
{
    if (payload == NULL || payload_len < NOTES_PAYLOAD_HEADER_BYTES ||
            payload[0] != 1U ||
            (payload[1] & (uint8_t)~NOTES_KNOWN_FLAGS) != 0U)
    {
        return ESP_ERR_INVALID_ARG;
    }
    const uint16_t text_len = (uint16_t)((uint16_t)payload[2] |
                                         ((uint16_t)payload[3] << 8));
    if (text_len == 0U || text_len > NOTES_TEXT_MAX_BYTES ||
            payload_len != (size_t)NOTES_PAYLOAD_HEADER_BYTES + text_len ||
            !_notes_utf8_valid(&payload[NOTES_PAYLOAD_HEADER_BYTES],
                               text_len) ||
            _notes_text_bytes_blank(&payload[NOTES_PAYLOAD_HEADER_BYTES],
                                    text_len))
    {
        return ESP_ERR_INVALID_ARG;
    }
    notes_record_t *record = _notes_record_alloc(
                                 id,
                                 (const char *)&payload[NOTES_PAYLOAD_HEADER_BYTES],
                                 text_len, payload[1]);
    if (record == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    *record_out = record;
    return ESP_OK;
}

static size_t _notes_smallest_visible_index(void)
{
    size_t smallest = 0U;
    for (size_t index = 1U; index < s_count; ++index)
    {
        if (s_records[index]->id < s_records[smallest]->id)
        {
            smallest = index;
        }
    }
    return smallest;
}

typedef struct notes_load_context
{
    notes_store_cancel_fn_t cancel_fn;
    void *cancel_context;
    uint8_t *payload;
    bool cancel_requested;
} notes_load_context_t;

static bool _notes_load_visit(const char *key, void *context)
{
    notes_load_context_t *load = context;
    if (load == NULL || load->payload == NULL)
    {
        s_load_error = ESP_ERR_INVALID_STATE;
        return false;
    }
    if (load->cancel_fn != NULL &&
            load->cancel_fn(load->cancel_context))
    {
        load->cancel_requested = true;
        return false;
    }
    uint32_t id = 0U;
    if (!_notes_key_parse(key, &id))
    {
        return true;
    }
    const esp_err_t used_result = _notes_used_add(id);
    if (used_result != ESP_OK)
    {
        s_load_error = used_result;
        return false;
    }
    size_t payload_len = NOTES_PAYLOAD_MAX_BYTES;
    esp_err_t result = app_storage_read(NOTES_APP_ID, key, load->payload,
                                        NOTES_PAYLOAD_MAX_BYTES, &payload_len);
    if (result == ESP_ERR_NOT_FOUND)
    {
        return true;
    }
    if (result == ESP_ERR_INVALID_CRC || result == ESP_ERR_INVALID_RESPONSE ||
            result == ESP_ERR_INVALID_SIZE)
    {
        ++s_corrupt_count;
        return true;
    }
    if (result != ESP_OK)
    {
        s_load_error = result;
        return false;
    }
    if (payload_len < NOTES_PAYLOAD_HEADER_BYTES ||
            payload_len > NOTES_PAYLOAD_MAX_BYTES)
    {
        ++s_corrupt_count;
        return true;
    }
    notes_record_t *record = NULL;
    const esp_err_t decoded = _notes_record_decode(load->payload, payload_len,
        id, &record);
    if (decoded == ESP_ERR_NO_MEM)
    {
        s_load_error = ESP_ERR_NO_MEM;
        return false;
    }
    if (decoded != ESP_OK)
    {
        ++s_corrupt_count;
        return true;
    }
    ++s_total_valid;
    if (s_count < NOTES_MAX_ITEMS)
    {
        s_records[s_count++] = record;
        return true;
    }
    const size_t victim = _notes_smallest_visible_index();
    if (record->id > s_records[victim]->id)
    {
        free(s_records[victim]);
        s_records[victim] = record;
    }
    else
    {
        free(record);
    }
    return true;
}

esp_err_t notes_store_init_ex(notes_store_cancel_fn_t cancelled,
                              void *context)
{
    if (atomic_load_explicit(&s_initialized, memory_order_acquire))
    {
        return ESP_OK;
    }
    _notes_store_clear_memory();
    s_load_error = ESP_OK;
    uint8_t *payload = malloc(NOTES_PAYLOAD_MAX_BYTES);
    if (payload == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    notes_load_context_t load =
    {
        .cancel_fn = cancelled,
        .cancel_context = context,
        .payload = payload,
        .cancel_requested = false,
    };
    const esp_err_t result = app_storage_list(NOTES_APP_ID,
        _notes_load_visit, &load);
    free(payload);
    if (!load.cancel_requested && cancelled != NULL &&
            cancelled(context))
    {
        load.cancel_requested = true;
    }
    if (result != ESP_OK || s_load_error != ESP_OK || load.cancel_requested)
    {
        const esp_err_t failure = load.cancel_requested ?
                                  ESP_ERR_INVALID_STATE :
                                  (result != ESP_OK ? result : s_load_error);
        _notes_store_clear_memory();
        s_load_error = ESP_OK;
        return failure != ESP_OK ? failure : ESP_ERR_INVALID_STATE;
    }
    s_load_error = ESP_OK;
    atomic_store_explicit(&s_initialized, true, memory_order_release);
    return ESP_OK;
}

esp_err_t notes_store_init(void)
{
    return notes_store_init_ex(NULL, NULL);
}

bool notes_store_is_initialized(void)
{
    return atomic_load_explicit(&s_initialized, memory_order_acquire);
}

void notes_store_deinit(void)
{
    _notes_store_clear_memory();
    atomic_store_explicit(&s_initialized, false, memory_order_release);
}

static uint32_t _notes_next_id(void)
{
    uint32_t maximum = 0U;
    for (size_t index = 0U; index < s_used_count; ++index)
    {
        if (s_used_ids[index] > maximum)
        {
            maximum = s_used_ids[index];
        }
    }
    if (maximum < UINT32_MAX)
    {
        return maximum + 1U;
    }
    /* Exhaustion is practically unreachable with 64 visible slots; retain a
     * deterministic lowest-free policy when the maximum reaches the end. */
    for (uint32_t candidate = 1U; ; ++candidate)
    {
        if (!_notes_used_contains(candidate))
        {
            return candidate;
        }
        if (candidate == UINT32_MAX)
        {
            break;
        }
    }
    return 0U;
}

esp_err_t notes_store_create(const char *text, uint8_t flags,
                             uint32_t *id_out)
{
    if (!notes_store_is_initialized())
    {
        return ESP_ERR_INVALID_STATE;
    }
    size_t text_len = 0U;
    esp_err_t result = _notes_text_validate(text, &text_len);
    if (result != ESP_OK)
    {
        return result;
    }
    result = _notes_flags_validate(flags);
    if (result != ESP_OK)
    {
        return result;
    }
    if (s_total_valid >= NOTES_MAX_ITEMS)
    {
        return ESP_ERR_NO_MEM;
    }
    const uint32_t id = _notes_next_id();
    if (id == 0U)
    {
        return ESP_ERR_NO_MEM;
    }
    size_t payload_len = 0U;
    uint8_t *payload = _notes_payload_build(text, text_len, flags,
                                            &payload_len);
    if (payload == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    notes_record_t *record = _notes_record_alloc(id, text, text_len, flags);
    if (record == NULL)
    {
        free(payload);
        return ESP_ERR_NO_MEM;
    }
    const esp_err_t used_result = _notes_used_add(id);
    if (used_result != ESP_OK)
    {
        free(record);
        free(payload);
        return used_result;
    }
    char key[NOTES_KEY_BYTES + 1U];
    _notes_key_format(id, key);
    result = app_storage_write(NOTES_APP_ID, key, payload, payload_len);
    free(payload);
    if (result != ESP_OK)
    {
        _notes_used_remove(id);
        free(record);
        return result;
    }
    s_records[s_count++] = record;
    ++s_total_valid;
    if (id_out != NULL)
    {
        *id_out = id;
    }
    return ESP_OK;
}

static bool _notes_visible_index(uint32_t id, size_t *index_out)
{
    for (size_t index = 0U; index < s_count; ++index)
    {
        if (s_records[index]->id == id)
        {
            *index_out = index;
            return true;
        }
    }
    return false;
}

esp_err_t notes_store_update(uint32_t id, const char *text, uint8_t flags)
{
    if (!notes_store_is_initialized())
    {
        return ESP_ERR_INVALID_STATE;
    }
    size_t index = 0U;
    if (!_notes_visible_index(id, &index))
    {
        return ESP_ERR_NOT_FOUND;
    }
    size_t text_len = 0U;
    esp_err_t result = _notes_text_validate(text, &text_len);
    if (result != ESP_OK)
    {
        return result;
    }
    result = _notes_flags_validate(flags);
    if (result != ESP_OK)
    {
        return result;
    }
    notes_record_t *record = _notes_record_alloc(id, text, text_len, flags);
    if (record == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    size_t payload_len = 0U;
    uint8_t *payload = _notes_payload_build(text, text_len, flags,
                                            &payload_len);
    if (payload == NULL)
    {
        free(record);
        return ESP_ERR_NO_MEM;
    }
    char key[NOTES_KEY_BYTES + 1U];
    _notes_key_format(id, key);
    result = app_storage_write(NOTES_APP_ID, key, payload, payload_len);
    free(payload);
    if (result != ESP_OK)
    {
        free(record);
        return result;
    }
    free(s_records[index]);
    s_records[index] = record;
    return ESP_OK;
}

esp_err_t notes_store_delete(uint32_t id)
{
    if (!notes_store_is_initialized())
    {
        return ESP_ERR_INVALID_STATE;
    }
    size_t index = 0U;
    if (!_notes_visible_index(id, &index))
    {
        return ESP_ERR_NOT_FOUND;
    }
    char key[NOTES_KEY_BYTES + 1U];
    _notes_key_format(id, key);
    const esp_err_t result = app_storage_remove(NOTES_APP_ID, key);
    if (result != ESP_OK)
    {
        return result;
    }
    free(s_records[index]);
    s_records[index] = s_records[s_count - 1U];
    s_records[--s_count] = NULL;
    _notes_used_remove(id);
    if (s_total_valid > 0U)
    {
        --s_total_valid;
    }
    return ESP_OK;
}

esp_err_t notes_store_clear_completed_ex(size_t *removed, size_t *failed,
        notes_store_cancel_fn_t cancelled,
        void *context)
{
    if (removed != NULL)
    {
        *removed = 0U;
    }
    if (failed != NULL)
    {
        *failed = 0U;
    }
    if (!notes_store_is_initialized())
    {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t completed[NOTES_MAX_ITEMS];
    size_t completed_count = 0U;
    for (size_t index = 0U; index < s_count; ++index)
    {
        const notes_record_t *record = s_records[index];
        if ((record->flags & NOTES_FLAG_TODO) != 0U &&
                (record->flags & NOTES_FLAG_DONE) != 0U)
        {
            completed[completed_count++] = record->id;
        }
    }
    for (size_t index = 0U; index < completed_count; ++index)
    {
        if (cancelled != NULL && cancelled(context))
        {
            return ESP_ERR_INVALID_STATE;
        }
        if (notes_store_delete(completed[index]) == ESP_OK)
        {
            if (removed != NULL)
            {
                ++(*removed);
            }
        }
        else if (failed != NULL)
        {
            ++(*failed);
        }
    }
    return ESP_OK;
}

esp_err_t notes_store_clear_completed(size_t *removed, size_t *failed)
{
    return notes_store_clear_completed_ex(removed, failed, NULL, NULL);
}

size_t notes_store_count(void)
{
    return notes_store_is_initialized() ? s_count : 0U;
}

bool notes_store_is_full(void)
{
    return notes_store_is_initialized() &&
           s_total_valid >= NOTES_MAX_ITEMS;
}

const notes_record_t *notes_store_find(uint32_t id)
{
    size_t index = 0U;
    if (!notes_store_is_initialized() || !_notes_visible_index(id, &index))
    {
        return NULL;
    }
    return s_records[index];
}

static uint8_t _notes_rank(const notes_record_t *record)
{
    if ((record->flags & NOTES_FLAG_PINNED) != 0U)
    {
        return 0U;
    }
    if ((record->flags & NOTES_FLAG_TODO) == 0U)
    {
        return 2U;
    }
    return (record->flags & NOTES_FLAG_DONE) != 0U ? 3U : 1U;
}

static bool _notes_before(const notes_record_t *left,
                          const notes_record_t *right)
{
    const uint8_t left_rank = _notes_rank(left);
    const uint8_t right_rank = _notes_rank(right);
    if (left_rank != right_rank)
    {
        return left_rank < right_rank;
    }
    return left->id > right->id;
}

size_t notes_store_sorted_ids(uint32_t *out, size_t capacity)
{
    if (!notes_store_is_initialized() || out == NULL || capacity == 0U)
    {
        return 0U;
    }
    const notes_record_t *ordered[NOTES_MAX_ITEMS];
    for (size_t index = 0U; index < s_count; ++index)
    {
        const notes_record_t *current = s_records[index];
        size_t slot = index;
        while (slot > 0U && _notes_before(current, ordered[slot - 1U]))
        {
            ordered[slot] = ordered[slot - 1U];
            --slot;
        }
        ordered[slot] = current;
    }
    const size_t limit = s_count < capacity ? s_count : capacity;
    for (size_t index = 0U; index < limit; ++index)
    {
        out[index] = ordered[index]->id;
    }
    return limit;
}

size_t notes_store_completed_count(void)
{
    if (!notes_store_is_initialized())
    {
        return 0U;
    }
    size_t count = 0U;
    for (size_t index = 0U; index < s_count; ++index)
    {
        const uint8_t flags = s_records[index]->flags;
        if ((flags & NOTES_FLAG_TODO) != 0U &&
                (flags & NOTES_FLAG_DONE) != 0U)
        {
            ++count;
        }
    }
    return count;
}

size_t notes_store_corrupt_count(void)
{
    return notes_store_is_initialized() ? s_corrupt_count : 0U;
}
