#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "apps_persistence.h"
#include "compass_app_persistence.h"
#include "flybirds_app_persistence.h"
#include "home_app_persistence.h"
#include "home_shortcuts.h"
#include "level_app_persistence.h"
#include "nv_storage.h"
#include "nvs.h"

#define TEST_KEY_CAPACITY   16U
#define TEST_BLOB_CAPACITY  258U
#define TEST_ENTRY_CAPACITY 5U

typedef struct test_entry
{
    char key[TEST_KEY_CAPACITY];
    uint8_t data[TEST_BLOB_CAPACITY];
    size_t size;
    bool present;
} test_entry_t;

static test_entry_t s_entries[TEST_ENTRY_CAPACITY];
static esp_err_t s_next_get_result;
static esp_err_t s_next_erase_result;

static test_entry_t *_find_entry(const char *key)
{
    for (size_t index = 0U; index < TEST_ENTRY_CAPACITY; ++index)
    {
        if (strcmp(s_entries[index].key, key) == 0)
        {
            return &s_entries[index];
        }
    }
    assert(0);
    return NULL;
}

esp_err_t nv_storage_set_blob(const char *key, const void *data, size_t length)
{
    assert(key != NULL);
    assert(data != NULL);
    assert(length <= TEST_BLOB_CAPACITY);
    test_entry_t *entry = _find_entry(key);
    memcpy(entry->data, data, length);
    entry->size = length;
    entry->present = true;
    return ESP_OK;
}

esp_err_t nv_storage_get_blob(const char *key, void *output, size_t *size)
{
    assert(output != NULL);
    assert(size != NULL);
    if (s_next_get_result != ESP_OK)
    {
        const esp_err_t result = s_next_get_result;

        s_next_get_result = ESP_OK;
        return result;
    }
    test_entry_t *entry = _find_entry(key);
    if (!entry->present)
    {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (*size < entry->size)
    {
        *size = entry->size;
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    memcpy(output, entry->data, entry->size);
    *size = entry->size;
    return ESP_OK;
}

esp_err_t nv_storage_erase_key(const char *key)
{
    if (s_next_erase_result != ESP_OK)
    {
        const esp_err_t result = s_next_erase_result;

        s_next_erase_result = ESP_OK;
        return result;
    }
    test_entry_t *entry = _find_entry(key);
    if (!entry->present)
    {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    entry->present = false;
    entry->size = 0U;
    return ESP_OK;
}

static void _test_reset(void)
{
    memset(s_entries, 0, sizeof(s_entries));
    memcpy(s_entries[0].key, "home_shortcut", sizeof("home_shortcut"));
    memcpy(s_entries[1].key, "level_cal", sizeof("level_cal"));
    memcpy(s_entries[2].key, "flybirds_pref", sizeof("flybirds_pref"));
    memcpy(s_entries[3].key, "home_style", sizeof("home_style"));
    memcpy(s_entries[4].key, "compass_cal", sizeof("compass_cal"));
    s_next_get_result = ESP_OK;
    s_next_erase_result = ESP_OK;
}

static void _test_absent_values_use_defaults(void)
{
    _test_reset();
    float roll_offset = 1.0F;
    float pitch_offset = 1.0F;
    assert(level_app_persistence_load(&roll_offset, &pitch_offset) == ESP_OK);
    assert(roll_offset == 0.0F);
    assert(pitch_offset == 0.0F);

    home_shortcut_prefs_t shortcuts;
    memset(&shortcuts, 0xAA, sizeof(shortcuts));
    assert(home_app_persistence_load(&shortcuts) == ESP_OK);
    assert(!shortcuts.configured);
    assert(shortcuts.count == 0U);

    flybirds_preferences_t preferences;
    memset(&preferences, 0xAA, sizeof(preferences));
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.best_score == 0U);
    assert(preferences.music);
    assert(preferences.sfx);
    assert(apps_factory_reset_persisted_state() == ESP_OK);
}

static void _test_save_load_and_factory_reset(void)
{
    _test_reset();
    assert(level_app_persistence_save(1.25F, -2.5F) == ESP_OK);
    float roll_offset = 0.0F;
    float pitch_offset = 0.0F;
    assert(level_app_persistence_load(&roll_offset, &pitch_offset) == ESP_OK);
    assert(roll_offset == 1.25F);
    assert(pitch_offset == -2.5F);

    flybirds_preferences_t preferences =
    {
        .best_score = 42U,
        .music = false,
        .sfx = true,
    };
    assert(flybirds_app_persistence_save(&preferences) == ESP_OK);
    memset(&preferences, 0, sizeof(preferences));
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.best_score == 42U);
    assert(!preferences.music);
    assert(preferences.sfx);

    home_shortcut_prefs_t shortcuts;
    memset(&shortcuts, 0, sizeof(shortcuts));
    shortcuts.configured = true;
    shortcuts.count = 2U;
    memcpy(shortcuts.app_ids[0], "calculator", sizeof("calculator"));
    memcpy(shortcuts.app_ids[1], "clock", sizeof("clock"));
    assert(home_app_persistence_save(&shortcuts) == ESP_OK);
    memset(&shortcuts, 0, sizeof(shortcuts));
    assert(home_app_persistence_load(&shortcuts) == ESP_OK);
    assert(shortcuts.configured);
    assert(shortcuts.count == 2U);
    assert(strcmp(shortcuts.app_ids[0], "calculator") == 0);
    assert(strcmp(shortcuts.app_ids[1], "clock") == 0);

    assert(apps_factory_reset_persisted_state() == ESP_OK);
    assert(!_find_entry("home_shortcut")->present);
    assert(!_find_entry("level_cal")->present);
    assert(!_find_entry("flybirds_pref")->present);
    assert(home_app_persistence_load(&shortcuts) == ESP_OK);
    assert(!shortcuts.configured);
    assert(shortcuts.count == 0U);
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.best_score == 0U);
    assert(preferences.music);
    assert(preferences.sfx);
    assert(apps_factory_reset_persisted_state() == ESP_OK);
}

static void _test_corrupted_blob_falls_back(void)
{
    _test_reset();
    flybirds_preferences_t preferences =
    {
        .best_score = 7U,
        .music = false,
        .sfx = false,
    };
    assert(flybirds_app_persistence_save(&preferences) == ESP_OK);
    test_entry_t *entry = _find_entry("flybirds_pref");
    assert(entry->size == 12U);
    /* Version lives in the first four bytes; a stale version must be ignored. */
    entry->data[0] = 0x02U;
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.best_score == 0U);
    assert(preferences.music);
    assert(preferences.sfx);

    assert(flybirds_app_persistence_save(&preferences) == ESP_OK);
    entry = _find_entry("flybirds_pref");
    entry->data[4] = 0xFFU; /* best score high byte: 0xFF07 > limit */
    entry->data[5] = 0xFFU;
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.best_score == 0U);

    assert(flybirds_app_persistence_save(&preferences) == ESP_OK);
    entry = _find_entry("flybirds_pref");
    entry->data[6] = 3U; /* music flag must be 0 or 1 */
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.music);

    entry->size = 4U;
    assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
    assert(preferences.best_score == 0U);
    assert(preferences.music);
    assert(preferences.sfx);
}

static void _test_oversized_preferences_use_defaults(void)
{
    _test_reset();
    test_entry_t *entry = _find_entry("flybirds_pref");
    entry->present = true;
    const size_t sizes[] = {13U, TEST_BLOB_CAPACITY};
    for (size_t index = 0U; index < sizeof(sizes) / sizeof(sizes[0]); ++index)
    {
        entry->size = sizes[index];
        memset(entry->data, 0xA5, sizeof(entry->data));
        flybirds_preferences_t preferences = {.best_score = 42U};
        assert(flybirds_app_persistence_load(&preferences) == ESP_OK);
        assert(preferences.best_score == 0U && preferences.music && preferences.sfx);
    }
}

static void _test_storage_errors_propagate(void)
{
    _test_reset();
    s_entries[0].present = true;
    s_entries[1].present = true;
    float roll_offset = 0.0F;
    float pitch_offset = 0.0F;
    s_next_get_result = ESP_FAIL;
    assert(level_app_persistence_load(&roll_offset, &pitch_offset) ==
           ESP_FAIL);

    flybirds_preferences_t preferences;
    s_next_get_result = ESP_FAIL;
    assert(flybirds_app_persistence_load(&preferences) == ESP_FAIL);

    s_next_erase_result = ESP_FAIL;
    assert(flybirds_app_persistence_reset() == ESP_FAIL);

    s_next_erase_result = ESP_FAIL;
    assert(apps_factory_reset_persisted_state() == ESP_FAIL);
    assert(_find_entry("home_shortcut")->present);
    assert(!_find_entry("level_cal")->present);
    assert(!_find_entry("flybirds_pref")->present);
}

static void test_home_style(void)
{
    _test_reset();
    home_style_prefs_t style;
    assert(home_style_load(&style) == ESP_OK);
    assert(style.style == HOME_STYLE_AQUARIUM && style.wallpaper[0] == '\0');

    const home_style_prefs_t today = {.style = HOME_STYLE_TODAY};
    assert(home_style_save(&today) == ESP_OK);
    assert(home_style_load(&style) == ESP_OK);
    assert(style.style == HOME_STYLE_TODAY && style.wallpaper[0] == '\0');

    const home_style_prefs_t saved = {.style = HOME_STYLE_PHOTO, .wallpaper = "海边.JPG"};
    assert(home_style_save(&saved) == ESP_OK);
    const home_shortcut_prefs_t shortcuts = {.configured = true, .count = 1U, .app_ids = {"clock"}};
    assert(home_app_persistence_save(&shortcuts) == ESP_OK);
    s_next_get_result = ESP_FAIL;
    assert(home_style_load(&style) == ESP_FAIL);
    assert(style.style == HOME_STYLE_AQUARIUM && style.wallpaper[0] == '\0');
    assert(home_style_load(&style) == ESP_OK);
    assert(style.style == saved.style && strcmp(style.wallpaper, saved.wallpaper) == 0);

    home_style_prefs_t invalid = {.style = HOME_STYLE_PHOTO, .wallpaper = "../IMG.JPG"};
    assert(home_style_save(&invalid) == ESP_ERR_INVALID_ARG);
    assert(apps_factory_reset_persisted_state() == ESP_OK);
    assert(!_find_entry("home_style")->present && !_find_entry("home_shortcut")->present);
    assert(home_style_load(&style) == ESP_OK);
    assert(style.style == HOME_STYLE_AQUARIUM && style.wallpaper[0] == '\0');

    test_entry_t *entry = _find_entry("home_style");
    assert(home_style_save(&saved) == ESP_OK);
    ++entry->data[0]; /* Unknown version. */
    assert(home_style_load(&style) == ESP_OK && style.style == HOME_STYLE_AQUARIUM);
    assert(home_style_save(&saved) == ESP_OK);
    entry->data[1] = HOME_STYLE_COUNT;
    assert(home_style_load(&style) == ESP_OK && style.style == HOME_STYLE_AQUARIUM);
    assert(home_style_save(&saved) == ESP_OK);
    memset(entry->data + 2, 'A', entry->size - 2U);
    assert(home_style_load(&style) == ESP_OK);
    assert(style.style == HOME_STYLE_AQUARIUM && style.wallpaper[0] == '\0');
}

static compass_profile_t _make_compass_profile(bool dual)
{
    compass_profile_t profile = {0};
    profile.sensor[0].strength_ut = 50.0F;
    profile.sensor[0].orientation = 5U;
    profile.sensor[0].bias.x = 12.5F;
    profile.sensor[0].bias.y = -30.0F;
    profile.sensor[0].bias.z = 299.0F;
    if (dual)
    {
        profile.sensor[1].strength_ut = 50.0F;
        profile.sensor[1].orientation = 7U;
        profile.sensor[1].bias.x = -299.0F;
        profile.sensor[1].bias.y = 40.0F;
        profile.sensor[1].bias.z = -10.0F;
    }
    return profile;
}

static void test_compass_persistence(void)
{
    _test_reset();
    assert(compass_app_persistence_load(NULL) == ESP_ERR_INVALID_ARG);
    assert(compass_app_persistence_save(NULL) == ESP_ERR_INVALID_ARG);
    assert(compass_app_persistence_reset() == ESP_OK);

    compass_profile_t profile = _make_compass_profile(false);
    assert(compass_profile_valid(&profile));
    assert(compass_app_persistence_save(&profile) == ESP_OK);
    compass_profile_t loaded;
    memset(&loaded, 0xAA, sizeof(loaded));
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    assert(memcmp(&loaded, &profile, sizeof(profile)) == 0);

    const compass_profile_t dual = _make_compass_profile(true);
    assert(compass_profile_valid(&dual));
    assert(compass_app_persistence_save(&dual) == ESP_OK);
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    assert(memcmp(&loaded, &dual, sizeof(dual)) == 0);

    compass_profile_t invalid = dual;
    invalid.sensor[1].orientation = 8U;
    assert(!compass_profile_valid(&invalid));
    assert(compass_app_persistence_save(&invalid) == ESP_ERR_INVALID_ARG);
    invalid = dual;
    invalid.sensor[1].strength_ut = -5.0F;
    assert(compass_app_persistence_save(&invalid) == ESP_ERR_INVALID_ARG);
    invalid = dual;
    invalid.sensor[0].bias.x = NAN;
    assert(compass_app_persistence_save(&invalid) == ESP_ERR_INVALID_ARG);
    invalid = dual;
    invalid.sensor[0].bias.y = 2000.0F;
    assert(compass_app_persistence_save(&invalid) == ESP_ERR_INVALID_ARG);
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    assert(memcmp(&loaded, &dual, sizeof(dual)) == 0);

    test_entry_t *entry = _find_entry("compass_cal");
    const size_t saved_size = entry->size;
    entry->size = saved_size - 1U;
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    compass_profile_t zero;
    memset(&zero, 0, sizeof(zero));
    assert(memcmp(&loaded, &zero, sizeof(zero)) == 0);
    entry->size = saved_size + 1U;
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    assert(memcmp(&loaded, &zero, sizeof(zero)) == 0);
    entry->size = saved_size;
    entry->data[0] ^= 0xFFU;
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    assert(memcmp(&loaded, &zero, sizeof(zero)) == 0);

    assert(compass_app_persistence_save(&dual) == ESP_OK);
    const float invalid_bias = INFINITY;
    memcpy(entry->data + sizeof(uint32_t) + offsetof(compass_profile_t, sensor[0].bias.x),
           &invalid_bias, sizeof(invalid_bias));
    assert(compass_app_persistence_load(&loaded) == ESP_OK);
    assert(memcmp(&loaded, &zero, sizeof(zero)) == 0);

    s_next_get_result = ESP_FAIL;
    assert(compass_app_persistence_load(&loaded) == ESP_FAIL);
    assert(memcmp(&loaded, &zero, sizeof(zero)) == 0);
    s_next_erase_result = ESP_FAIL;
    assert(compass_app_persistence_reset() == ESP_FAIL);
    assert(entry->present);
    assert(compass_app_persistence_reset() == ESP_OK);
    assert(!entry->present);
    assert(compass_app_persistence_reset() == ESP_OK);
    assert(compass_app_persistence_save(&dual) == ESP_OK);
    assert(apps_factory_reset_persisted_state() == ESP_OK);
    assert(!entry->present);
}

int main(void)
{
    _test_absent_values_use_defaults();
    _test_save_load_and_factory_reset();
    _test_corrupted_blob_falls_back();
    _test_oversized_preferences_use_defaults();
    _test_storage_errors_propagate();
    test_home_style();
    test_compass_persistence();
    return 0;
}
