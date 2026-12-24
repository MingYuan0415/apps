#ifndef __APP_UI_IME_H__
#define __APP_UI_IME_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_ui.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief One pinyin spelling and its candidate characters. */
typedef struct app_ui_ime_pinyin_entry
{
    const char *py; /**< Pinyin spelling. */
    const char *py_mb; /**< Candidate UTF-8 characters for this spelling. */
} app_ui_ime_pinyin_entry_t;

/** @brief Maximum text areas one page can bind to one IME instance. */
#define APP_UI_IME_MAX_TEXTAREAS 4U

/** @brief Maximum number of T9 digits in one Chinese composition. */
#define APP_UI_IME_T9_MAX_DIGITS 8U

/** @brief Maximum number of pinyin spellings shown for one T9 sequence. */
#define APP_UI_IME_T9_MAX_ALTERNATIVES 16U

/** @brief Number of columns shared by all candidate rows. */
#define APP_UI_IME_CANDIDATE_COLUMNS 6U

/** @brief The first row reserves its final column for expansion. */
#define APP_UI_IME_COMPACT_COLUMNS (APP_UI_IME_CANDIDATE_COLUMNS - 1U)

/** @brief Extra candidate rows below the shared first row. */
#define APP_UI_IME_CANDIDATE_ROWS 2U

/** @brief Number of punctuation or pinyin actions beside the K9 pad. */
#define APP_UI_IME_RAIL_KEYS 3U

/** @brief Maximum candidate characters buffered per composition. */
#define APP_UI_IME_CANDIDATE_BUFFER_BYTES 1024U

/** @brief Keyboard language selected for one bound text area. */
typedef enum app_ui_ime_language
{
    APP_UI_IME_LANGUAGE_EN = 0, /**< Latin, number and symbol keyboard. */
    APP_UI_IME_LANGUAGE_ZH,     /**< Pinyin keyboard with Chinese candidates. */
} app_ui_ime_language_t;

/** @brief One text area owned by a page and bound to the shared IME. */
typedef struct app_ui_ime_textarea_config
{
    const char *placeholder; /**< Optional placeholder text. */
    const char *initial_text; /**< Optional initial text. */
    uint32_t max_length; /**< Maximum number of characters; zero removes the cap. */
    uint32_t max_bytes; /**< Maximum UTF-8 bytes; zero removes the cap. */
    bool password; /**< Render the text area in password mode. */
    bool allow_chinese; /**< Allow the bottom-left language key to select pinyin. */
    app_ui_ime_language_t default_language; /**< Language used on first focus. */
    bool multiline; /**< Allow newlines and leave sizing to the caller. */
    bool enter_newline; /**< Confirm key requests a newline instead of hiding. */
} app_ui_ime_textarea_config_t;

/** @brief One text area-to-IME binding. */
typedef struct app_ui_ime_binding
{
    lv_obj_t *textarea; /**< Bound text area, or NULL for an unused slot. */
    app_ui_ime_language_t language; /**< Language currently selected for this field. */
    bool allow_chinese; /**< True when the field may switch to pinyin. */
    bool enter_newline; /**< True when the confirm key acts as a newline key. */
    uint32_t max_bytes; /**< UTF-8 byte limit for this field, or zero. */
} app_ui_ime_binding_t;

/**
 * @brief Page-owned input method state.
 *
 * The object lives in the page's private state and is created in MOUNT and
 * destroyed in UNMOUNT before app_ui_page_destroy(). The keyboard host is a
 * normal flex child of app_ui_page_t.root, so showing it shrinks the page
 * content instead of covering the focused field. Chinese uses an app-owned T9
 * state machine and a phone-style nine-key pad; English uses a separate LVGL
 * keyboard for the text and number pages and an app-owned scrollable symbol
 * page.
 */
typedef struct app_ui_ime
{
    app_ui_page_t *page; /**< Page whose root owns the keyboard host. */
    lv_obj_t *host; /**< Bottom keyboard container, hidden while idle. */
    lv_obj_t *en_keyboard; /**< English text/number keyboard. */
    lv_obj_t *symbol_page; /**< Scrollable English symbol page. */
    lv_obj_t *language_button; /**< Floating language switch over the English keyboard. */
    lv_obj_t *composition_bar; /**< Slim pinyin composition strip. */
    lv_obj_t *composition_label; /**< Pinyin spelling in the composition strip. */
    lv_obj_t *candidate_bar; /**< First row shared between compact and expanded results. */
    lv_obj_t *candidate_buttons[APP_UI_IME_COMPACT_COLUMNS]; /**< Candidate slots. */
    lv_obj_t *candidate_expand_button; /**< Expands the candidate grid. */
    lv_obj_t *candidate_expanded; /**< Candidate grid replacing the K9 pad when expanded. */
    lv_obj_t *candidate_expanded_buttons[APP_UI_IME_CANDIDATE_ROWS *
                                         APP_UI_IME_CANDIDATE_COLUMNS];
    lv_obj_t *candidate_expanded_status; /**< "page/total" label in the grid. */
    lv_obj_t *candidate_expanded_prev; /**< Previous expanded page. */
    lv_obj_t *candidate_expanded_next; /**< Next expanded page. */
    lv_obj_t *k9_pad; /**< Phone-style nine-key pad. */
    lv_obj_t *k9_rail; /**< Context-sensitive punctuation / pinyin rail. */
    lv_obj_t *k9_rail_buttons[APP_UI_IME_RAIL_KEYS]; /**< Pinyin or punctuation keys. */
    lv_obj_t *k9_bottom_bar; /**< Language, cursor, space and commit row. */
    lv_obj_t *k9_language_button; /**< Chinese-to-English switch key. */
    lv_obj_t *k9_ok_button; /**< K9 bottom-right confirm/newline key. */
    lv_obj_t *symbol_ok_button; /**< Symbol page bottom-right confirm/newline key. */
    app_ui_ime_binding_t bindings[APP_UI_IME_MAX_TEXTAREAS];
    size_t binding_count;
    lv_obj_t *active_textarea;
    bool language_zh;
    bool visible;
    uint8_t surface; /**< Internal surface enum (K9 or English page). */
    bool return_to_chinese; /**< Return from a number/symbol page to K9. */
    char t9_digits[APP_UI_IME_T9_MAX_DIGITS + 1U]; /**< Typed T9 digits. */
    size_t t9_digit_count;
    const app_ui_ime_pinyin_entry_t *t9_alternatives[APP_UI_IME_T9_MAX_ALTERNATIVES];
    size_t t9_alternative_count;
    size_t t9_alternative_index;
    size_t t9_rail_page;
    char t9_candidates[APP_UI_IME_CANDIDATE_BUFFER_BYTES]; /**< Merged candidate UTF-8. */
    size_t t9_candidate_count;
    size_t t9_expanded_page;
    bool t9_expanded;
} app_ui_ime_t;

/**
 * @brief Create the hidden keyboard host under a page root.
 *
 * @param page is the mounted page that owns the IME.
 * @param ime receives the initialized state; any existing contents are
 *            discarded.
 * @return ESP_OK on success, otherwise an allocation/state error.
 */
esp_err_t app_ui_ime_create(app_ui_page_t *page, app_ui_ime_t *ime);

/**
 * @brief Create one text area inside a page container and bind it to the IME.
 *
 * The created text area is fully styled by this component because app_theme
 * deliberately removes textarea from the default theme's widget mask. Fields
 * with enter_newline set show the keyboard confirm key as a newline key and
 * deliver LV_EVENT_READY without committing or hiding; the owning page still
 * commits the active composition and inserts the newline.
 *
 * @param ime is the page-owned IME.
 * @param parent is the container that receives the text area.
 * @param config describes the field behaviour.
 * @return Created text area, or NULL on invalid arguments/allocation failure.
 */
lv_obj_t *app_ui_ime_add_textarea(app_ui_ime_t *ime, lv_obj_t *parent,
                                  const app_ui_ime_textarea_config_t *config);

/**
 * @brief Show the keyboard for one bound text area.
 * @param ime is the page-owned IME.
 * @param textarea is a text area previously returned by app_ui_ime_add_textarea.
 */
void app_ui_ime_show_for(app_ui_ime_t *ime, lv_obj_t *textarea);

/**
 * @brief Commit any active composition into the active text area.
 *
 * A pending composition is committed as its selected candidate. The keyboard
 * stays visible; on failure the composition is retained.
 *
 * @param ime is the page-owned IME.
 * @return True when committed or when no composition was pending; false when
 *         the commit failed.
 */
bool app_ui_ime_commit(app_ui_ime_t *ime);

/**
 * @brief Report the UTF-8 byte length of the candidate that commit() inserts.
 *
 * @param ime is the page-owned IME.
 * @return Byte length of the first pending candidate, or zero when no
 *         composition is pending or no candidate is available.
 */
size_t app_ui_ime_pending_commit_bytes(const app_ui_ime_t *ime);

/** @brief Hide the keyboard and clear the active text area binding. */
void app_ui_ime_hide(app_ui_ime_t *ime);

/**
 * @brief Hide the keyboard during page PAUSE and discard in-progress pinyin.
 *
 * The page-owned IME handle stays valid. Any in-progress T9 composition is
 * discarded before the keyboard host is hidden.
 *
 * @param ime is the page-owned IME.
 */
void app_ui_ime_pause(app_ui_ime_t *ime);

/**
 * @brief Destroy every object owned by the IME.
 *
 * Removes the event callbacks registered on bound text areas, the page
 * content, and the host, then deletes the floating candidate grid before the
 * keyboard host; every other keyboard object is a child of the host and is
 * freed with it.
 *
 * Must run before app_ui_page_destroy(): the host and floating candidate grid
 * are children of the page root, and the callbacks reference page->content.
 *
 * @param ime is the page-owned IME.
 */
void app_ui_ime_destroy(app_ui_ime_t *ime);

/**
 * @brief Set the language of the active text area.
 * @param ime is the page-owned IME.
 * @param language selects the English or Chinese keyboard.
 */
void app_ui_ime_set_language(app_ui_ime_t *ime,
                             app_ui_ime_language_t language);

#ifdef __cplusplus
}
#endif

#endif /* __APP_UI_IME_H__ */
