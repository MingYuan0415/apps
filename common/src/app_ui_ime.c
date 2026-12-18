/**
 * @file app_ui_ime.c
 * @brief Page-owned pinyin/English input method shared by built-in Apps.
 */

#define DBG_TAG "app_ui_ime"
#include "mt_log.h"

#include "app_ui_ime.h"

#include "app_ui_theme.h"
#include "app_theme_colors.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

#define APP_UI_IME_CANDIDATE_HEIGHT 44
#define APP_UI_IME_COMPOSITION_HEIGHT 24
#define APP_UI_IME_KEY_ROW_HEIGHT 44
#define APP_UI_IME_KEY_ROWS 5
#define APP_UI_IME_KEY_HEIGHT \
    (APP_UI_IME_KEY_ROW_HEIGHT * APP_UI_IME_KEY_ROWS)
#define APP_UI_IME_K9_ROWS 3U
#define APP_UI_IME_K9_ROW_HEIGHT 56
#define APP_UI_IME_K9_PAD_HEIGHT (APP_UI_IME_K9_ROWS * APP_UI_IME_K9_ROW_HEIGHT)
#define APP_UI_IME_K9_BOTTOM_HEIGHT 44
/* The floating English language key replaces the bottom-left key; keep its
 * visible height at the 6 mm touch floor even though the keyboard row is 44. */
#define APP_UI_IME_LANGUAGE_KEY_HEIGHT 52
#define APP_UI_IME_K9_RAIL_WIDTH 64
#define APP_UI_IME_SYMBOL_COLUMNS 6U
#define APP_UI_IME_SYMBOL_ROWS 10U
#define APP_UI_IME_SYMBOL_BUTTON_HEIGHT 44
#define APP_UI_IME_ROW_GAP 4

#define APP_UI_IME_RAIL_PAGE_SENTINEL 0xFFFFU

typedef enum ime_surface
{
    IME_SURFACE_K9 = 0,
    IME_SURFACE_EN_LOWER,
    IME_SURFACE_EN_UPPER,
    IME_SURFACE_EN_NUMBER,
    IME_SURFACE_EN_SYMBOL,
} ime_surface_t;

typedef enum ime_k9_action
{
    IME_K9_ACTION_DIGIT = 0,
    IME_K9_ACTION_BACKSPACE,
    IME_K9_ACTION_RETYPE,
    IME_K9_ACTION_SYMBOL,
    IME_K9_ACTION_NUMBER,
    IME_K9_ACTION_LANGUAGE,
    IME_K9_ACTION_SPACE,
    IME_K9_ACTION_LEFT,
    IME_K9_ACTION_RIGHT,
    IME_K9_ACTION_OK,
    IME_K9_ACTION_PUNCTUATION,
    IME_K9_ACTION_LITERAL,
} ime_k9_action_t;

typedef struct ime_k9_key_desc
{
    const char *top;
    const char *bottom;
    const char *value;
    ime_k9_action_t action;
} ime_k9_key_desc_t;

/* Phone-like English keyboard. */
#define APP_UI_IME_KEY_WIDTH(width) \
    (LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_POPOVER | (width))
#define APP_UI_IME_ACTION_KEY(width) (LV_KEYBOARD_CTRL_BUTTON_FLAGS | (width))
#define APP_UI_IME_CLICK_KEY(width) (LV_BUTTONMATRIX_CTRL_CLICK_TRIG | (width))
#define APP_UI_IME_REPEAT_KEY(width) (LV_BUTTONMATRIX_CTRL_CHECKED | (width))

static const char *const s_ime_en_lower_map[] =
{
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    LV_SYMBOL_KEYBOARD, "123", "SPACE", ",", ".", LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t s_ime_en_lower_ctrl[] =
{
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_ACTION_KEY(6),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_REPEAT_KEY(7),
    APP_UI_IME_ACTION_KEY(5), APP_UI_IME_ACTION_KEY(5), APP_UI_IME_KEY_WIDTH(10), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_ACTION_KEY(5)
};

static const char *const s_ime_en_upper_map[] =
{
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    LV_SYMBOL_KEYBOARD, "123", "SPACE", ",", ".", LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t s_ime_en_upper_ctrl[] =
{
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_ACTION_KEY(6),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_REPEAT_KEY(7),
    APP_UI_IME_ACTION_KEY(5), APP_UI_IME_ACTION_KEY(5), APP_UI_IME_KEY_WIDTH(10), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_ACTION_KEY(5)
};

extern const app_ui_ime_pinyin_entry_t app_ui_ime_pinyin_dict[];

static const char *const s_ime_en_number_map[] =
{
    "/", "1", "2", "3", LV_SYMBOL_BACKSPACE, "\n",
    "*", "4", "5", "6", ".", "\n",
    "+", "7", "8", "9", "@", "\n",
    "-", "#+=", "0", "ABC", LV_SYMBOL_OK, ""
};
static const char *const s_ime_en_lower_newline_map[] =
{
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    LV_SYMBOL_KEYBOARD, "123", "SPACE", ",", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *const s_ime_en_upper_newline_map[] =
{
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    LV_SYMBOL_KEYBOARD, "123", "SPACE", ",", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *const s_ime_en_number_newline_map[] =
{
    "/", "1", "2", "3", LV_SYMBOL_BACKSPACE, "\n",
    "*", "4", "5", "6", ".", "\n",
    "+", "7", "8", "9", "@", "\n",
    "-", "#+=", "0", "ABC", LV_SYMBOL_NEW_LINE, ""
};
static const lv_buttonmatrix_ctrl_t s_ime_en_number_ctrl[] =
{
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_ACTION_KEY(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_CLICK_KEY(4),
    APP_UI_IME_KEY_WIDTH(4), APP_UI_IME_ACTION_KEY(5),
    APP_UI_IME_ACTION_KEY(4)
};

static const char *const s_ime_symbols[][APP_UI_IME_SYMBOL_COLUMNS] =
{
    { "，", "。", "？", "！", "、", "；" },
    { "：", "“", "”", "‘", "’", "…" },
    { "（", "）", "《", "》", "【", "】" },
    { "—", "·", "～", "¥", "℃", "°" },
    { ",", ".", "?", "!", ";", ":" },
    { "'", "\"", "(", ")", "[", "]" },
    { "{", "}", "<", ">", "/", "\\" },
    { "@", "#", "$", "%", "&", "*" },
    { "+", "-", "=", "_", "|", "^" },
    { "~", "±", "×", "÷", "€", "£" }
};

static const ime_k9_key_desc_t s_k9_number =
{
    "1", "123", "1", IME_K9_ACTION_NUMBER
};
static const ime_k9_key_desc_t s_k9_2 =
{
    "2", "ABC", "2", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_3 =
{
    "3", "DEF", "3", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_4 =
{
    "4", "GHI", "4", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_5 =
{
    "5", "JKL", "5", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_6 =
{
    "6", "MNO", "6", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_7 =
{
    "7", "PQRS", "7", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_8 =
{
    "8", "TUV", "8", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_9 =
{
    "9", "WXYZ", "9", IME_K9_ACTION_DIGIT
};
static const ime_k9_key_desc_t s_k9_0 =
{
    "0", "", "0", IME_K9_ACTION_LITERAL
};
static const ime_k9_key_desc_t s_k9_backspace =
{
    LV_SYMBOL_BACKSPACE, "", LV_SYMBOL_BACKSPACE, IME_K9_ACTION_BACKSPACE
};
static const ime_k9_key_desc_t s_k9_retype =
{
    "重输", "", "重输", IME_K9_ACTION_RETYPE
};
static const ime_k9_key_desc_t s_k9_punctuation[] =
{
    { "，", "", "，", IME_K9_ACTION_PUNCTUATION },
    { "。", "", "。", IME_K9_ACTION_PUNCTUATION },
    { "？", "", "？", IME_K9_ACTION_PUNCTUATION },
    { "！", "", "！", IME_K9_ACTION_PUNCTUATION },
};
static const ime_k9_key_desc_t s_k9_bottom_symbol =
{
    "符", "", "符", IME_K9_ACTION_SYMBOL
};
static const ime_k9_key_desc_t s_k9_bottom_language =
{
    "中/英", "", "中/英", IME_K9_ACTION_LANGUAGE
};
static const ime_k9_key_desc_t s_k9_bottom_left =
{
    LV_SYMBOL_LEFT, "", LV_SYMBOL_LEFT, IME_K9_ACTION_LEFT
};
static const ime_k9_key_desc_t s_k9_bottom_space =
{
    "空格", "", "空格", IME_K9_ACTION_SPACE
};
static const ime_k9_key_desc_t s_k9_bottom_right =
{
    LV_SYMBOL_RIGHT, "", LV_SYMBOL_RIGHT, IME_K9_ACTION_RIGHT
};
static const ime_k9_key_desc_t s_k9_bottom_ok =
{
    LV_SYMBOL_OK, "", LV_SYMBOL_OK, IME_K9_ACTION_OK
};

static void _ime_refresh_composition(app_ui_ime_t *ime);
static void _ime_refresh_rail(app_ui_ime_t *ime);
static void _ime_refresh_candidate_buttons(app_ui_ime_t *ime);
static void _ime_refresh_expanded(app_ui_ime_t *ime);
static void _ime_t9_rebuild(app_ui_ime_t *ime);
static void _ime_t9_reset(app_ui_ime_t *ime);
static bool _ime_commit_or_clear(app_ui_ime_t *ime);
static void _ime_update_keyboards(app_ui_ime_t *ime);
static void _ime_activate(app_ui_ime_t *ime, lv_obj_t *textarea);
static void _ime_set_surface(app_ui_ime_t *ime, ime_surface_t surface);
static void _ime_language_event(lv_event_t *event);
static void _ime_en_key_event(lv_event_t *event);
static void _ime_k9_key_event(lv_event_t *event);
static void _ime_rail_event(lv_event_t *event);
static void _ime_candidate_event(lv_event_t *event);
static void _ime_candidate_expand_event(lv_event_t *event);
static void _ime_candidate_expanded_event(lv_event_t *event);
static void _ime_candidate_expanded_page_event(lv_event_t *event);
static void _ime_limit_textarea_bytes(app_ui_ime_t *ime, lv_obj_t *textarea);
static void _ime_host_size_event(lv_event_t *event);
static void _ime_background_event(lv_event_t *event);

static app_ui_ime_binding_t *_ime_find_binding(app_ui_ime_t *ime,
        lv_obj_t *textarea)
{
    if (ime == NULL || textarea == NULL)
    {
        return NULL;
    }
    for (size_t index = 0U; index < ime->binding_count; ++index)
    {
        if (ime->bindings[index].textarea == textarea)
        {
            return &ime->bindings[index];
        }
    }
    return NULL;
}

static app_ui_ime_binding_t *_ime_active_binding(app_ui_ime_t *ime)
{
    return ime != NULL ? _ime_find_binding(ime, ime->active_textarea) : NULL;
}

static void _ime_style_button(lv_obj_t *button)
{
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_RAIN_TINT),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button, lv_color_hex(APP_UI_COLOR_RAIN_TINT),
                              LV_STATE_CHECKED);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_text_color(button, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(button, app_ui_font(APP_THEME_FONT_SMALL), 0);
    app_ui_click_only(button);
}

static void _ime_style_keyboard(lv_obj_t *keyboard)
{
    lv_obj_set_style_bg_color(keyboard, lv_color_hex(APP_UI_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(keyboard, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(keyboard, 0, 0);
    lv_obj_set_style_radius(keyboard, 0, 0);
    lv_obj_set_style_pad_top(keyboard, 4, 0);
    lv_obj_set_style_pad_bottom(keyboard, 4, 0);
    lv_obj_set_style_pad_left(keyboard, 4, 0);
    lv_obj_set_style_pad_right(keyboard, 4, 0);
    lv_obj_set_style_pad_gap(keyboard, 4, 0);

    lv_obj_set_style_bg_color(keyboard,
                              lv_color_hex(APP_UI_COLOR_SURFACE_HI),
                              LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(keyboard, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keyboard,
                              lv_color_hex(APP_UI_COLOR_RAIN_TINT),
                              LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(keyboard,
                              lv_color_hex(APP_UI_COLOR_RAIN_TINT),
                              LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_radius(keyboard, APP_UI_RADIUS_CONTROL, LV_PART_ITEMS);
    lv_obj_set_style_border_width(keyboard, 0, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(keyboard, 0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(keyboard, lv_color_hex(APP_UI_COLOR_TEXT),
                                LV_PART_ITEMS);
    lv_obj_set_style_text_font(keyboard, LV_FONT_DEFAULT, LV_PART_ITEMS);
}

static void _ime_english_maps_apply(lv_obj_t *keyboard, bool enter_newline)
{
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER,
                        enter_newline ? s_ime_en_lower_newline_map :
                        s_ime_en_lower_map, s_ime_en_lower_ctrl);
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_UPPER,
                        enter_newline ? s_ime_en_upper_newline_map :
                        s_ime_en_upper_map, s_ime_en_upper_ctrl);
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_NUMBER,
                        enter_newline ? s_ime_en_number_newline_map :
                        s_ime_en_number_map, s_ime_en_number_ctrl);
}

static void _ime_english_maps_install(lv_obj_t *keyboard)
{
    _ime_english_maps_apply(keyboard, false);
    lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
}

static void _ime_action_key_apply(lv_obj_t *button, bool enter_newline)
{
    if (button == NULL)
    {
        return;
    }
    lv_obj_t *label = lv_obj_get_child(button, 0);
    if (label == NULL)
    {
        return;
    }
    lv_obj_set_style_text_font(label,
                               enter_newline ?
                               app_ui_font(APP_THEME_FONT_SMALL) :
                               LV_FONT_DEFAULT, 0);
    lv_label_set_text(label, enter_newline ? "换行" : LV_SYMBOL_OK);
}

static void _ime_style_textarea(lv_obj_t *textarea)
{
    lv_obj_set_style_bg_color(textarea, lv_color_hex(APP_UI_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(textarea, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(textarea, 1, 0);
    lv_obj_set_style_border_color(textarea,
                                  lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
    lv_obj_set_style_radius(textarea, APP_UI_RADIUS_CONTROL, 0);
    lv_obj_set_style_pad_left(textarea, 12, 0);
    lv_obj_set_style_pad_right(textarea, 12, 0);
    lv_obj_set_style_pad_top(textarea, 12, 0);
    lv_obj_set_style_pad_bottom(textarea, 12, 0);
    lv_obj_set_style_text_color(textarea, lv_color_hex(APP_UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(textarea, app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_obj_set_style_text_color(textarea,
                                lv_color_hex(APP_UI_COLOR_FAINT),
                                LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_font(textarea,
                               app_ui_font(APP_THEME_FONT_BODY),
                               LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_width(textarea, 2, LV_PART_CURSOR);
    lv_obj_set_style_border_width(textarea, 0, LV_PART_CURSOR | LV_STATE_DISABLED);
    lv_obj_set_style_border_color(textarea,
                                  lv_color_hex(APP_UI_COLOR_RAIN),
                                  LV_PART_CURSOR);
    lv_obj_set_style_bg_color(textarea,
                              lv_color_hex(APP_UI_COLOR_RAIN_TINT),
                              LV_PART_SELECTED);
}

static lv_obj_t *_ime_label_create(lv_obj_t *parent, const char *text,
                                   const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    if (label == NULL)
    {
        return NULL;
    }
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_label_set_text(label, text != NULL ? text : "");
    return label;
}

static void _ime_label_set(lv_obj_t *label, const char *text)
{
    if (label != NULL)
    {
        lv_label_set_text(label, text != NULL ? text : "");
    }
}

static void _ime_make_passive(lv_obj_t *object)
{
    /* Generic containers start clickable, scrollable and elastic in LVGL 9.
     * Only the explicit symbol-page scroller may own a scroll gesture. */
    app_ui_make_passive(object, false);
}

static bool _ime_is_symbol_text(const char *text)
{
    if (text == NULL)
    {
        return false;
    }
    return strcmp(text, LV_SYMBOL_BACKSPACE) == 0 ||
           strcmp(text, LV_SYMBOL_KEYBOARD) == 0 ||
           strcmp(text, LV_SYMBOL_NEW_LINE) == 0 ||
           strcmp(text, LV_SYMBOL_LEFT) == 0 ||
           strcmp(text, LV_SYMBOL_RIGHT) == 0 ||
           strcmp(text, LV_SYMBOL_OK) == 0 ||
           strcmp(text, LV_SYMBOL_DOWN) == 0;
}


static lv_obj_t *_ime_key_button_create(lv_obj_t *parent,
                                        const ime_k9_key_desc_t *desc,
                                        lv_event_cb_t callback,
                                        app_ui_ime_t *ime)
{
    lv_obj_t *button = lv_button_create(parent);
    if (button == NULL)
    {
        return NULL;
    }
    _ime_style_button(button);
    lv_obj_set_ext_click_area(button, 2);
    lv_obj_set_width(button, 0);
    lv_obj_set_height(button, LV_PCT(100));
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(button, 2, 0);
    lv_obj_set_user_data(button, (void *)desc);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, ime);
    lv_obj_add_event_cb(button, callback, LV_EVENT_LONG_PRESSED, ime);
    if (desc != NULL && desc->top != NULL && desc->top[0] != '\0')
    {
        _ime_label_create(button, desc->top,
                          _ime_is_symbol_text(desc->top) ? LV_FONT_DEFAULT :
                          app_ui_font(APP_THEME_FONT_SMALL),
                          lv_color_hex(APP_UI_COLOR_MUTED));
    }
    if (desc != NULL && desc->bottom != NULL && desc->bottom[0] != '\0')
    {
        _ime_label_create(button, desc->bottom,
                          _ime_is_symbol_text(desc->bottom) ? LV_FONT_DEFAULT :
                          app_ui_font(APP_THEME_FONT_SMALL),
                          lv_color_hex(APP_UI_COLOR_TEXT));
    }
    return button;
}

static lv_obj_t *_ime_candidate_button_create(lv_obj_t *parent,
        lv_event_cb_t callback, app_ui_ime_t *ime)
{
    lv_obj_t *button = lv_button_create(parent);
    if (button == NULL)
    {
        return NULL;
    }
    _ime_style_button(button);
    lv_obj_set_ext_click_area(button, 4);
    lv_obj_set_width(button, 0);
    lv_obj_set_height(button, APP_UI_IME_CANDIDATE_HEIGHT - 8);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, ime);
    _ime_label_create(button, "", app_ui_font(APP_THEME_FONT_SMALL),
                      lv_color_hex(APP_UI_COLOR_TEXT));
    return button;
}

static bool _ime_utf8_decode(const unsigned char *cursor, size_t *length)
{
    if (cursor == NULL || length == NULL || *cursor == '\0')
    {
        return false;
    }
    const unsigned char first = cursor[0];
    if ((first & 0x80U) == 0U)
    {
        *length = 1U;
        return true;
    }
    size_t expected = 0U;
    if ((first & 0xE0U) == 0xC0U)
    {
        expected = 2U;
    }
    else if ((first & 0xF0U) == 0xE0U)
    {
        expected = 3U;
    }
    else if ((first & 0xF8U) == 0xF0U)
    {
        expected = 4U;
    }
    else
    {
        return false;
    }
    for (size_t index = 1U; index < expected; ++index)
    {
        if (cursor[index] == '\0' || (cursor[index] & 0xC0U) != 0x80U)
        {
            return false;
        }
    }
    *length = expected;
    return true;
}

static size_t _ime_text_char_count(const char *text)
{
    size_t count = 0U;
    const unsigned char *cursor = (const unsigned char *)text;
    while (cursor != NULL && *cursor != '\0')
    {
        size_t length = 0U;
        if (_ime_utf8_decode(cursor, &length))
        {
            cursor += length;
        }
        else
        {
            /* Keep malformed input bounded: count one byte at a time. */
            ++cursor;
        }
        ++count;
    }
    return count;
}

static bool _ime_text_char_at(const char *text, size_t index, char *out,
                              size_t out_size)
{
    const unsigned char *cursor = (const unsigned char *)text;
    size_t current = 0U;
    if (text == NULL || out == NULL || out_size == 0U)
    {
        return false;
    }
    while (*cursor != '\0' && current < index)
    {
        size_t length = 0U;
        if (!_ime_utf8_decode(cursor, &length))
        {
            ++cursor;
        }
        else
        {
            cursor += length;
        }
        ++current;
    }
    if (*cursor == '\0' || current != index)
    {
        return false;
    }
    size_t length = 0U;
    if (!_ime_utf8_decode(cursor, &length) || length >= out_size)
    {
        return false;
    }
    memcpy(out, cursor, length);
    out[length] = '\0';
    return true;
}

static char _ime_digit_for_letter(char letter)
{
    if (letter >= 'a' && letter <= 'c')
    {
        return '2';
    }
    if (letter >= 'd' && letter <= 'f')
    {
        return '3';
    }
    if (letter >= 'g' && letter <= 'i')
    {
        return '4';
    }
    if (letter >= 'j' && letter <= 'l')
    {
        return '5';
    }
    if (letter >= 'm' && letter <= 'o')
    {
        return '6';
    }
    if (letter >= 'p' && letter <= 's')
    {
        return '7';
    }
    if (letter >= 't' && letter <= 'v')
    {
        return '8';
    }
    if (letter >= 'w' && letter <= 'z')
    {
        return '9';
    }
    return '\0';
}

static bool _ime_pinyin_digits_match(const char *pinyin, const char *digits,
                                     bool prefix)
{
    if (pinyin == NULL || digits == NULL)
    {
        return false;
    }
    const size_t digits_length = strlen(digits);
    const size_t pinyin_length = strlen(pinyin);
    if ((!prefix && pinyin_length != digits_length) ||
            (prefix && pinyin_length < digits_length))
    {
        return false;
    }
    for (size_t index = 0U; index < digits_length; ++index)
    {
        if (_ime_digit_for_letter(pinyin[index]) != digits[index])
        {
            return false;
        }
    }
    return true;
}

static size_t _ime_dict_entry_count(void)
{
    size_t count = 0U;
    while (app_ui_ime_pinyin_dict[count].py != NULL)
    {
        ++count;
    }
    return count;
}

static bool _ime_t9_digits_match_any(const char *digits)
{
    if (digits == NULL || digits[0] == '\0')
    {
        return true;
    }
    const size_t entry_count = _ime_dict_entry_count();
    for (size_t index = 0U; index < entry_count; ++index)
    {
        const app_ui_ime_pinyin_entry_t *entry = &app_ui_ime_pinyin_dict[index];
        if (_ime_pinyin_digits_match(entry->py, digits, false) ||
                _ime_pinyin_digits_match(entry->py, digits, true))
        {
            return true;
        }
    }
    return false;
}

static void _ime_append_candidate_chars(app_ui_ime_t *ime, const char *chars)
{
    if (chars == NULL)
    {
        return;
    }
    const size_t current = strlen(ime->t9_candidates);
    const size_t added = strlen(chars);
    if (current + added >= sizeof(ime->t9_candidates))
    {
        return;
    }
    memcpy(ime->t9_candidates + current, chars, added + 1U);
}

static const char *_ime_selected_pinyin(const app_ui_ime_t *ime)
{
    if (ime->t9_alternative_count == 0U ||
            ime->t9_alternative_index >= ime->t9_alternative_count)
    {
        return "";
    }
    return ime->t9_alternatives[ime->t9_alternative_index]->py;
}

static void _ime_t9_rebuild(app_ui_ime_t *ime)
{
    if (ime->t9_digit_count == 0U)
    {
        /* An empty digit sequence matches every dictionary entry as a prefix;
         * there is no composition to rebuild in that state. */
        ime->t9_alternative_count = 0U;
        ime->t9_alternative_index = 0U;
        ime->t9_candidates[0] = '\0';
        ime->t9_candidate_count = 0U;
        return;
    }
    const size_t entry_count = _ime_dict_entry_count();
    ime->t9_alternative_count = 0U;
    ime->t9_candidates[0] = '\0';
    for (size_t index = 0U; index < entry_count; ++index)
    {
        const app_ui_ime_pinyin_entry_t *entry = &app_ui_ime_pinyin_dict[index];
        if (ime->t9_alternative_count >= APP_UI_IME_T9_MAX_ALTERNATIVES)
        {
            break;
        }
        if (_ime_pinyin_digits_match(entry->py, ime->t9_digits, false))
        {
            ime->t9_alternatives[ime->t9_alternative_count++] = entry;
        }
    }
    if (ime->t9_alternative_count == 0U)
    {
        /* Keep the pad useful before a full syllable is known: expose a
         * bounded prefix list instead of showing an empty composition. */
        for (size_t index = 0U; index < entry_count; ++index)
        {
            const app_ui_ime_pinyin_entry_t *entry = &app_ui_ime_pinyin_dict[index];
            if (ime->t9_alternative_count >= APP_UI_IME_T9_MAX_ALTERNATIVES)
            {
                break;
            }
            if (_ime_pinyin_digits_match(entry->py, ime->t9_digits, true))
            {
                ime->t9_alternatives[ime->t9_alternative_count++] = entry;
            }
        }
    }
    if (ime->t9_alternative_index >= ime->t9_alternative_count)
    {
        ime->t9_alternative_index = 0U;
    }
    if (ime->t9_alternative_count > 0U)
    {
        const size_t selected = ime->t9_alternative_index;
        _ime_append_candidate_chars(ime,
                                    ime->t9_alternatives[selected]->py_mb);
        for (size_t index = 0U; index < ime->t9_alternative_count; ++index)
        {
            if (index != selected)
            {
                _ime_append_candidate_chars(ime,
                                            ime->t9_alternatives[index]->py_mb);
            }
        }
    }
    ime->t9_candidate_count = _ime_text_char_count(ime->t9_candidates);
    if (ime->t9_candidate_page * APP_UI_IME_CANDIDATE_COLUMNS >=
            ime->t9_candidate_count)
    {
        ime->t9_candidate_page = 0U;
    }
}

static void _ime_t9_reset(app_ui_ime_t *ime)
{
    ime->t9_digits[0] = '\0';
    ime->t9_digit_count = 0U;
    ime->t9_alternative_count = 0U;
    ime->t9_alternative_index = 0U;
    ime->t9_rail_page = 0U;
    ime->t9_candidates[0] = '\0';
    ime->t9_candidate_count = 0U;
    ime->t9_candidate_page = 0U;
    ime->t9_expanded_page = 0U;
    ime->t9_expanded = false;
    _ime_refresh_composition(ime);
}

static void _ime_t9_append_digit(app_ui_ime_t *ime, char digit)
{
    if (ime->t9_digit_count >= APP_UI_IME_T9_MAX_DIGITS ||
            digit < '2' || digit > '9')
    {
        return;
    }
    char candidate[APP_UI_IME_T9_MAX_DIGITS + 1U];
    memcpy(candidate, ime->t9_digits, ime->t9_digit_count);
    candidate[ime->t9_digit_count] = digit;
    candidate[ime->t9_digit_count + 1U] = '\0';
    if (!_ime_t9_digits_match_any(candidate))
    {
        /* A digit that cannot begin any known syllable must not erase the
         * current composition or its candidates. */
        return;
    }
    memcpy(ime->t9_digits, candidate, ime->t9_digit_count + 2U);
    ime->t9_digit_count++;
    ime->t9_alternative_index = 0U;
    ime->t9_rail_page = 0U;
    ime->t9_candidate_page = 0U;
    ime->t9_expanded_page = 0U;
    ime->t9_expanded = false;
    _ime_t9_rebuild(ime);
    _ime_refresh_composition(ime);
}

static void _ime_t9_pop_digit(app_ui_ime_t *ime)
{
    if (ime->t9_digit_count == 0U)
    {
        return;
    }
    --ime->t9_digit_count;
    ime->t9_digits[ime->t9_digit_count] = '\0';
    ime->t9_alternative_index = 0U;
    ime->t9_rail_page = 0U;
    ime->t9_candidate_page = 0U;
    ime->t9_expanded_page = 0U;
    ime->t9_expanded = false;
    _ime_t9_rebuild(ime);
    _ime_refresh_composition(ime);
}

static bool _ime_can_insert_text(app_ui_ime_t *ime, lv_obj_t *textarea,
                                 const char *text)
{
    if (ime == NULL || textarea == NULL || text == NULL)
    {
        return true;
    }
    app_ui_ime_binding_t *binding = _ime_find_binding(ime, textarea);
    if (binding == NULL || binding->max_bytes == 0U)
    {
        return true;
    }
    const char *current = lv_textarea_get_text(textarea);
    const size_t current_len = current != NULL ? strlen(current) : 0U;
    const size_t add_len = strlen(text);
    return add_len <= binding->max_bytes &&
           current_len <= binding->max_bytes - add_len;
}

static bool _ime_commit_candidate_index(app_ui_ime_t *ime, size_t index)
{
    char character[8];
    if (!_ime_text_char_at(ime->t9_candidates, index, character,
                           sizeof(character)) || ime->active_textarea == NULL)
    {
        return false;
    }
    if (!_ime_can_insert_text(ime, ime->active_textarea, character))
    {
        return false;
    }
    lv_textarea_add_text(ime->active_textarea, character);
    _ime_limit_textarea_bytes(ime, ime->active_textarea);
    _ime_t9_reset(ime);
    return true;
}

static bool _ime_commit_or_clear(app_ui_ime_t *ime)
{
    if (ime == NULL || ime->t9_digit_count == 0U)
    {
        return true;
    }
    const bool committed = _ime_commit_candidate_index(ime, 0U);
    if (!committed)
    {
        /* Clear an unrecoverable composition even though the caller must not
         * proceed with its pending action. */
        _ime_t9_reset(ime);
    }
    return committed;
}

static void _ime_confirm_action(app_ui_ime_t *ime)
{
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    if (binding != NULL && binding->enter_newline)
    {
        if (ime->active_textarea != NULL)
        {
            (void)lv_obj_send_event(ime->active_textarea, LV_EVENT_READY,
                                    NULL);
        }
        return;
    }
    if (_ime_commit_or_clear(ime) && ime->active_textarea != NULL)
    {
        (void)lv_obj_send_event(ime->active_textarea, LV_EVENT_READY, NULL);
    }
}

static void _ime_insert_text(app_ui_ime_t *ime, const char *text)
{
    if (ime == NULL || ime->active_textarea == NULL || text == NULL ||
            text[0] == '\0')
    {
        return;
    }
    if (!_ime_commit_or_clear(ime))
    {
        return;
    }
    if (!_ime_can_insert_text(ime, ime->active_textarea, text))
    {
        return;
    }
    lv_textarea_add_text(ime->active_textarea, text);
    _ime_limit_textarea_bytes(ime, ime->active_textarea);
}

static void _ime_refresh_rail(app_ui_ime_t *ime)
{
    if (ime->k9_rail == NULL)
    {
        return;
    }
    const bool pinyin_mode = ime->t9_digit_count > 0U &&
                             ime->t9_alternative_count > 1U;
    const size_t page_size = ime->t9_alternative_count <= 4U ? 4U : 3U;
    size_t page_count = pinyin_mode ?
                        (ime->t9_alternative_count + page_size - 1U) / page_size : 1U;
    if (page_count == 0U)
    {
        page_count = 1U;
    }
    if (ime->t9_rail_page >= page_count)
    {
        ime->t9_rail_page = 0U;
    }
    for (size_t index = 0U; index < 4U; ++index)
    {
        lv_obj_t *button = ime->k9_rail_buttons[index];
        if (button == NULL)
        {
            continue;
        }
        lv_obj_remove_state(button, LV_STATE_CHECKED);
        const size_t alternative_index = ime->t9_rail_page * page_size + index;
        /* The fourth rail slot belongs to the paged alternative list only
         * when the page actually has four slots. For five or more
         * alternatives the page size is three; reserving slot 3 for the page
         * control keeps every alternative reachable instead of silently
         * showing the first entry of the next page. */
        const bool has_alternative = pinyin_mode && index < page_size &&
                                     alternative_index < ime->t9_alternative_count;
        const bool has_page = pinyin_mode && page_count > 1U &&
                              index == page_size;
        if (has_alternative)
        {
            _ime_label_set(lv_obj_get_child(button, 0),
                           ime->t9_alternatives[alternative_index]->py);
            lv_obj_set_user_data(button,
                                 (void *)(uintptr_t)(alternative_index + 1U));
            lv_obj_set_hidden(button, false);
            if (alternative_index == ime->t9_alternative_index)
            {
                lv_obj_add_state(button, LV_STATE_CHECKED);
            }
        }
        else if (has_page)
        {
            _ime_label_set(lv_obj_get_child(button, 0), "…");
            lv_obj_set_user_data(button,
                                 (void *)(uintptr_t)APP_UI_IME_RAIL_PAGE_SENTINEL);
            lv_obj_set_hidden(button, false);
        }
        else if (!pinyin_mode)
        {
            _ime_label_set(lv_obj_get_child(button, 0),
                           s_k9_punctuation[index].value);
            lv_obj_set_user_data(button, (void *)&s_k9_punctuation[index]);
            lv_obj_set_hidden(button, false);
        }
        else
        {
            lv_obj_set_hidden(button, true);
        }
    }
}

static void _ime_refresh_candidate_buttons(app_ui_ime_t *ime)
{
    if (ime->candidate_bar == NULL)
    {
        return;
    }
    const bool visible = ime->t9_digit_count > 0U &&
                         ime->t9_candidate_count > 0U;
    lv_obj_set_hidden(ime->candidate_bar, !visible);
    if (!visible)
    {
        return;
    }
    for (size_t index = 0U; index < APP_UI_IME_CANDIDATE_COLUMNS; ++index)
    {
        lv_obj_t *button = ime->candidate_buttons[index];
        if (button == NULL)
        {
            continue;
        }
        char character[8];
        const size_t candidate_index =
            ime->t9_candidate_page * APP_UI_IME_CANDIDATE_COLUMNS + index;
        const bool available = _ime_text_char_at(ime->t9_candidates,
            candidate_index,
            character,
            sizeof(character));
        lv_obj_set_hidden(button, !available);
        if (available)
        {
            _ime_label_set(lv_obj_get_child(button, 0), character);
            lv_obj_set_user_data(button, (void *)(uintptr_t)(candidate_index + 1U));
        }
    }
    const size_t first = ime->t9_candidate_page * APP_UI_IME_CANDIDATE_COLUMNS;
    const bool has_more = ime->t9_candidate_count >
                          first + APP_UI_IME_CANDIDATE_COLUMNS;
    lv_obj_set_hidden(ime->candidate_expand_button, !has_more);
}

static void _ime_refresh_expanded(app_ui_ime_t *ime)
{
    if (ime->candidate_expanded == NULL)
    {
        return;
    }
    if (!ime->t9_expanded || ime->t9_candidate_count == 0U)
    {
        lv_obj_set_hidden(ime->candidate_expanded, true);
        return;
    }
    const size_t page_size = APP_UI_IME_CANDIDATE_ROWS *
                             APP_UI_IME_CANDIDATE_COLUMNS;
    size_t page_count = (ime->t9_candidate_count + page_size - 1U) / page_size;
    if (page_count == 0U)
    {
        page_count = 1U;
    }
    if (ime->t9_expanded_page >= page_count)
    {
        ime->t9_expanded_page = page_count - 1U;
    }
    for (size_t index = 0U; index < page_size; ++index)
    {
        lv_obj_t *button = ime->candidate_expanded_buttons[index];
        if (button == NULL)
        {
            continue;
        }
        char character[8];
        const size_t candidate_index = ime->t9_expanded_page * page_size + index;
        const bool available = _ime_text_char_at(ime->t9_candidates,
            candidate_index,
            character,
            sizeof(character));
        lv_obj_set_hidden(button, !available);
        if (available)
        {
            _ime_label_set(lv_obj_get_child(button, 0), character);
            lv_obj_set_user_data(button, (void *)(uintptr_t)(candidate_index + 1U));
        }
    }
    char status[24];
    snprintf(status, sizeof(status), "%u/%u",
             (unsigned)(ime->t9_expanded_page + 1U),
             (unsigned)page_count);
    _ime_label_set(ime->candidate_expanded_status, status);
    lv_obj_set_hidden(ime->candidate_expanded_prev,
                      ime->t9_expanded_page == 0U);
    lv_obj_set_hidden(ime->candidate_expanded_next,
                      ime->t9_expanded_page + 1U >= page_count);
    /* Measure the keyboard first, then size the floating grid so it stops
     * exactly above the K9 bottom bar. The panel is a root child because it
     * must be allowed to overlay the keypad rows. */
    lv_obj_set_hidden(ime->candidate_expanded, true);
    lv_obj_update_layout(ime->page->root);
    const int32_t host_y = lv_obj_get_y(ime->host);
    const int32_t bar_y = lv_obj_get_y(ime->candidate_bar);
    const int32_t bar_height = lv_obj_get_height(ime->candidate_bar);
    int32_t panel_height = APP_UI_IME_CANDIDATE_HEIGHT * 4U + 12U;
    if (ime->k9_bottom_bar != NULL)
    {
        const int32_t bottom_y = lv_obj_get_y(ime->k9_bottom_bar);
        const int32_t available =
            bottom_y - bar_y - bar_height - APP_UI_IME_ROW_GAP;
        if (available > 0)
        {
            panel_height = available;
        }
    }
    lv_obj_set_height(ime->candidate_expanded, panel_height);
    lv_obj_set_pos(ime->candidate_expanded, 0, host_y + bar_y + bar_height);
    lv_obj_set_hidden(ime->candidate_expanded, false);
    lv_obj_update_layout(ime->page->root);
}

static void _ime_refresh_composition(app_ui_ime_t *ime)
{
    if (ime == NULL)
    {
        return;
    }
    const bool active = ime->t9_digit_count > 0U;
    const bool chinese_surface = ime->language_zh &&
                                 ime->surface == IME_SURFACE_K9;
    const char *pinyin = active ? _ime_selected_pinyin(ime) : "";
    if (ime->composition_bar != NULL)
    {
        lv_obj_set_hidden(ime->composition_bar,
                          !active || !chinese_surface || pinyin[0] == '\0');
    }
    if (active && ime->composition_label != NULL)
    {
        lv_label_set_text(ime->composition_label, pinyin);
    }
    if (!chinese_surface)
    {
        if (ime->candidate_bar != NULL)
        {
            lv_obj_set_hidden(ime->candidate_bar, true);
        }
        if (ime->candidate_expanded != NULL)
        {
            lv_obj_set_hidden(ime->candidate_expanded, true);
        }
        _ime_refresh_rail(ime);
        return;
    }
    _ime_refresh_rail(ime);
    _ime_refresh_candidate_buttons(ime);
    _ime_refresh_expanded(ime);
}

static void _ime_update_keyboards(app_ui_ime_t *ime)
{
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    lv_obj_t *textarea = binding != NULL ? binding->textarea : NULL;
    const bool chinese = binding != NULL && binding->allow_chinese &&
                         binding->language == APP_UI_IME_LANGUAGE_ZH;
    const bool enter_newline = binding != NULL && binding->enter_newline;
    ime->language_zh = chinese;
    _ime_action_key_apply(ime->k9_ok_button, enter_newline);
    _ime_action_key_apply(ime->symbol_ok_button, enter_newline);
    if (ime->en_keyboard != NULL)
    {
        _ime_english_maps_apply(ime->en_keyboard, enter_newline);
    }
    const bool k9_visible = chinese && ime->surface == IME_SURFACE_K9;
    const bool symbol_visible = !k9_visible &&
                                ime->surface == IME_SURFACE_EN_SYMBOL;
    if (ime->k9_pad != NULL)
    {
        lv_obj_set_hidden(ime->k9_pad, !k9_visible);
    }
    if (ime->k9_bottom_bar != NULL)
    {
        lv_obj_set_hidden(ime->k9_bottom_bar, !k9_visible);
    }
    if (ime->en_keyboard != NULL)
    {
        const bool english_visible = !k9_visible && !symbol_visible;
        lv_obj_set_hidden(ime->en_keyboard, !english_visible);
        lv_keyboard_set_textarea(ime->en_keyboard,
                                 english_visible ? textarea : NULL);
    }
    if (ime->symbol_page != NULL)
    {
        lv_obj_set_hidden(ime->symbol_page, !symbol_visible);
    }
    if (ime->language_button != NULL)
    {
        const bool english_surface = ime->surface == IME_SURFACE_EN_LOWER ||
                                     ime->surface == IME_SURFACE_EN_UPPER;
        lv_obj_set_hidden(ime->language_button,
                          binding == NULL || !binding->allow_chinese ||
                          chinese || !english_surface);
    }
    if (ime->k9_language_button != NULL)
    {
        lv_obj_set_hidden(ime->k9_language_button, !k9_visible ||
                          binding == NULL || !binding->allow_chinese);
        _ime_label_set(lv_obj_get_child(ime->k9_language_button, 0), "EN");
    }
    _ime_refresh_composition(ime);
}

static void _ime_apply_en_font(app_ui_ime_t *ime)
{
    if (ime->en_keyboard == NULL)
    {
        return;
    }
    lv_obj_set_style_text_font(ime->en_keyboard, LV_FONT_DEFAULT,
                               LV_PART_ITEMS);
}

static void _ime_apply_en_mode(app_ui_ime_t *ime)
{
    if (ime->en_keyboard == NULL)
    {
        return;
    }
    /* EN_SYMBOL is a separate scrollable page; changing the hidden English
     * keyboard mode at the same time would briefly redraw it as a text
     * keyboard before _ime_update_keyboards hides it. */
    if (ime->surface == IME_SURFACE_EN_SYMBOL)
    {
        return;
    }
    lv_keyboard_mode_t mode = LV_KEYBOARD_MODE_TEXT_LOWER;
    if (ime->surface == IME_SURFACE_EN_UPPER)
    {
        mode = LV_KEYBOARD_MODE_TEXT_UPPER;
    }
    else if (ime->surface == IME_SURFACE_EN_NUMBER)
    {
        mode = LV_KEYBOARD_MODE_NUMBER;
    }
    lv_keyboard_set_mode(ime->en_keyboard, mode);
    _ime_apply_en_font(ime);
}

static void _ime_set_surface(app_ui_ime_t *ime, ime_surface_t surface)
{
    if (ime == NULL || ime->active_textarea == NULL)
    {
        return;
    }
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    /* K9 is only valid for a field that explicitly permits Chinese. Validate
     * before mutating surface state; otherwise a stale caller can leave the
     * logical surface at K9 while the visible keyboard remains on a
     * number/symbol page. */
    if (surface == IME_SURFACE_K9 &&
            (binding == NULL || !binding->allow_chinese))
    {
        return;
    }
    ime->surface = (uint8_t)surface;
    if (surface == IME_SURFACE_K9)
    {
        binding->language = APP_UI_IME_LANGUAGE_ZH;
        ime->return_to_chinese = false;
    }
    else if (surface == IME_SURFACE_EN_LOWER ||
             surface == IME_SURFACE_EN_UPPER)
    {
        if (binding != NULL)
        {
            binding->language = APP_UI_IME_LANGUAGE_EN;
        }
        ime->return_to_chinese = false;
    }
    else if ((surface == IME_SURFACE_EN_NUMBER ||
              surface == IME_SURFACE_EN_SYMBOL) &&
             !ime->language_zh)
    {
        /* Entering a number/symbol page from an English surface must not
         * inherit a stale return-to-K9 marker from an earlier Chinese entry. */
        ime->return_to_chinese = false;
    }
    _ime_apply_en_mode(ime);
    _ime_update_keyboards(ime);
    if (ime->host != NULL)
    {
        lv_obj_update_layout(ime->page->root);
        lv_obj_scroll_to_view_recursive(ime->active_textarea, LV_ANIM_OFF);
    }
}

static void _ime_k9_action_execute(app_ui_ime_t *ime,
                                   const ime_k9_key_desc_t *desc)
{
    if (ime == NULL || desc == NULL)
    {
        return;
    }
    switch (desc->action)
    {
    case IME_K9_ACTION_DIGIT:
        if (desc->value != NULL && desc->value[0] != '\0')
        {
            _ime_t9_append_digit(ime, desc->value[0]);
        }
        break;
    case IME_K9_ACTION_BACKSPACE:
        if (ime->t9_digit_count > 0U)
        {
            _ime_t9_pop_digit(ime);
        }
        else if (ime->active_textarea != NULL)
        {
            lv_textarea_delete_char(ime->active_textarea);
            _ime_limit_textarea_bytes(ime, ime->active_textarea);
        }
        break;
    case IME_K9_ACTION_RETYPE:
        if (ime->t9_digit_count > 0U)
        {
            _ime_t9_reset(ime);
        }
        else if (ime->active_textarea != NULL)
        {
            lv_textarea_set_text(ime->active_textarea, "");
        }
        break;
    case IME_K9_ACTION_SPACE:
        _ime_insert_text(ime, " ");
        break;
    case IME_K9_ACTION_LEFT:
        if (_ime_commit_or_clear(ime) && ime->active_textarea != NULL)
        {
            lv_textarea_cursor_left(ime->active_textarea);
        }
        break;
    case IME_K9_ACTION_RIGHT:
        if (_ime_commit_or_clear(ime) && ime->active_textarea != NULL)
        {
            lv_textarea_cursor_right(ime->active_textarea);
        }
        break;
    case IME_K9_ACTION_OK:
        _ime_confirm_action(ime);
        break;
    case IME_K9_ACTION_SYMBOL:
        (void)_ime_commit_or_clear(ime);
        ime->return_to_chinese = true;
        _ime_set_surface(ime, IME_SURFACE_EN_SYMBOL);
        break;
    case IME_K9_ACTION_NUMBER:
        (void)_ime_commit_or_clear(ime);
        ime->return_to_chinese = true;
        _ime_set_surface(ime, IME_SURFACE_EN_NUMBER);
        break;
    case IME_K9_ACTION_PUNCTUATION:
    case IME_K9_ACTION_LITERAL:
        _ime_insert_text(ime, desc->value);
        break;
    default:
        break;
    }
}

static void _ime_k9_key_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    const ime_k9_key_desc_t *desc = target != NULL ?
                                    lv_obj_get_user_data(target) : NULL;
    if (ime == NULL || desc == NULL)
    {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_LONG_PRESSED)
    {
        if (desc->action == IME_K9_ACTION_DIGIT &&
                desc->value != NULL && desc->value[0] != '\0')
        {
            _ime_insert_text(ime, desc->value);
            lv_indev_t *indev = lv_event_get_indev(event);
            if (indev != NULL)
            {
                /* Consume the release so it cannot also run the T9 click. */
                lv_indev_wait_release(indev);
            }
        }
        return;
    }
    if (code != LV_EVENT_CLICKED)
    {
        return;
    }
    if (desc->action == IME_K9_ACTION_LANGUAGE)
    {
        /* The language key has a stable label managed by
         * _ime_update_keyboards; use the shared language path. */
        app_ui_ime_binding_t *binding = _ime_active_binding(ime);
        if (binding != NULL && binding->allow_chinese)
        {
            _ime_commit_or_clear(ime);
            _ime_set_surface(ime, ime->language_zh ?
                             IME_SURFACE_EN_LOWER : IME_SURFACE_K9);
        }
    }
    else
    {
        _ime_k9_action_execute(ime, desc);
    }
}

static void _ime_rail_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    if (ime == NULL || lv_event_get_code(event) != LV_EVENT_CLICKED ||
            target == NULL)
    {
        return;
    }
    const uintptr_t value = (uintptr_t)lv_obj_get_user_data(target);
    const bool pinyin_mode = ime->t9_digit_count > 0U &&
                             ime->t9_alternative_count > 1U;
    if (pinyin_mode)
    {
        const size_t page_size = ime->t9_alternative_count <= 4U ? 4U : 3U;
        if (value == APP_UI_IME_RAIL_PAGE_SENTINEL)
        {
            const size_t page_count =
                (ime->t9_alternative_count + page_size - 1U) / page_size;
            ime->t9_rail_page = (ime->t9_rail_page + 1U) % page_count;
        }
        else if (value > 0U && value <= ime->t9_alternative_count)
        {
            ime->t9_alternative_index = value - 1U;
            ime->t9_rail_page = (value - 1U) / page_size;
            ime->t9_candidate_page = 0U;
            ime->t9_expanded_page = 0U;
            _ime_t9_rebuild(ime);
        }
        _ime_refresh_composition(ime);
    }
    else if (value != 0U && value != APP_UI_IME_RAIL_PAGE_SENTINEL)
    {
        const ime_k9_key_desc_t *desc = (const ime_k9_key_desc_t *)value;
        _ime_insert_text(ime, desc->value);
    }
}

static void _ime_candidate_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    if (ime == NULL || lv_event_get_code(event) != LV_EVENT_CLICKED ||
            target == NULL)
    {
        return;
    }
    const uintptr_t value = (uintptr_t)lv_obj_get_user_data(target);
    if (value > 0U)
    {
        (void)_ime_commit_candidate_index(ime, value - 1U);
    }
}

static void _ime_candidate_expand_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    if (ime == NULL || lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    ime->t9_expanded = !ime->t9_expanded;
    ime->t9_expanded_page = 0U;
    _ime_refresh_composition(ime);
}

static void _ime_candidate_expanded_event(lv_event_t *event)
{
    _ime_candidate_event(event);
}

static void _ime_candidate_expanded_page_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    if (ime == NULL || lv_event_get_code(event) != LV_EVENT_CLICKED ||
            target == NULL)
    {
        return;
    }
    const uintptr_t delta = (uintptr_t)lv_obj_get_user_data(target);
    if (delta == 1U)
    {
        ime->t9_expanded_page = ime->t9_expanded_page == 0U ? 0U :
                                ime->t9_expanded_page - 1U;
    }
    else
    {
        ++ime->t9_expanded_page;
    }
    _ime_refresh_expanded(ime);
}

static void _ime_language_event(lv_event_t *event)
{
    app_ui_ime_t *ime = event != NULL ? lv_event_get_user_data(event) : NULL;
    if (ime == NULL)
    {
        return;
    }
    if (event != NULL && lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    if (binding == NULL || !binding->allow_chinese)
    {
        return;
    }
    if (!_ime_commit_or_clear(ime))
    {
        return;
    }
    _ime_set_surface(ime, ime->language_zh ? IME_SURFACE_EN_LOWER :
                     IME_SURFACE_K9);
}

static void _ime_symbol_key_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    if (ime == NULL || target == NULL ||
            lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    lv_obj_t *label = lv_obj_get_child(target, 0);
    const char *text = label != NULL ? lv_label_get_text(label) : NULL;
    if (text != NULL && text[0] != '\0')
    {
        _ime_insert_text(ime, text);
    }
}

static void _ime_symbol_action_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_current_target(event);
    if (ime == NULL || target == NULL ||
            lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    lv_obj_t *label = lv_obj_get_child(target, 0);
    const char *text = label != NULL ? lv_label_get_text(label) : NULL;
    if (text == NULL)
    {
        return;
    }
    if (strcmp(text, "ABC") == 0 || strcmp(text, "abc") == 0)
    {
        const bool to_chinese = ime->return_to_chinese;
        ime->return_to_chinese = false;
        if (_ime_commit_or_clear(ime))
        {
            _ime_set_surface(ime, to_chinese ? IME_SURFACE_K9 :
                             IME_SURFACE_EN_LOWER);
        }
    }
    else if (strcmp(text, "123") == 0)
    {
        _ime_set_surface(ime, IME_SURFACE_EN_NUMBER);
    }
    else if (strcmp(text, "SPACE") == 0 || strcmp(text, "空格") == 0)
    {
        _ime_insert_text(ime, " ");
    }
    else if (strcmp(text, LV_SYMBOL_BACKSPACE) == 0)
    {
        if (ime->active_textarea != NULL)
        {
            lv_textarea_delete_char(ime->active_textarea);
            _ime_limit_textarea_bytes(ime, ime->active_textarea);
        }
    }
    else if (strcmp(text, LV_SYMBOL_OK) == 0 ||
             strcmp(text, "换行") == 0)
    {
        _ime_confirm_action(ime);
    }
}

static void _ime_en_key_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    if (ime == NULL || ime->en_keyboard == NULL ||
            lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED)
    {
        return;
    }
    const uint32_t id = lv_buttonmatrix_get_selected_button(ime->en_keyboard);
    if (id == LV_BUTTONMATRIX_BUTTON_NONE)
    {
        return;
    }
    const char *text = lv_buttonmatrix_get_button_text(ime->en_keyboard, id);
    if (text == NULL)
    {
        return;
    }
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    if (strcmp(text, LV_SYMBOL_KEYBOARD) == 0 && binding != NULL &&
            binding->allow_chinese)
    {
        _ime_commit_or_clear(ime);
        _ime_set_surface(ime, IME_SURFACE_K9);
        lv_event_stop_processing(event);
        return;
    }
    if (strcmp(text, "123") == 0)
    {
        _ime_commit_or_clear(ime);
        _ime_set_surface(ime, IME_SURFACE_EN_NUMBER);
        lv_event_stop_processing(event);
        return;
    }
    if (strcmp(text, "#+=") == 0)
    {
        _ime_commit_or_clear(ime);
        _ime_set_surface(ime, IME_SURFACE_EN_SYMBOL);
        lv_event_stop_processing(event);
        return;
    }
    if (strcmp(text, "SPACE") == 0)
    {
        _ime_insert_text(ime, " ");
        lv_event_stop_processing(event);
        return;
    }
    if (strcmp(text, "ABC") == 0)
    {
        if (ime->surface == IME_SURFACE_EN_LOWER)
        {
            _ime_set_surface(ime, IME_SURFACE_EN_UPPER);
        }
        else
        {
            const bool to_chinese = ime->return_to_chinese;
            ime->return_to_chinese = false;
            _ime_commit_or_clear(ime);
            _ime_set_surface(ime, to_chinese ? IME_SURFACE_K9 :
                             IME_SURFACE_EN_LOWER);
        }
        lv_event_stop_processing(event);
        return;
    }
    if (strcmp(text, "abc") == 0)
    {
        _ime_set_surface(ime, IME_SURFACE_EN_LOWER);
        lv_event_stop_processing(event);
        return;
    }
    if ((strcmp(text, LV_SYMBOL_NEW_LINE) == 0 ||
            strcmp(text, LV_SYMBOL_OK) == 0) &&
            _ime_active_binding(ime) != NULL &&
            _ime_active_binding(ime)->enter_newline)
    {
        _ime_confirm_action(ime);
        lv_event_stop_processing(event);
        return;
    }
    if (!_ime_is_symbol_text(text) &&
            !_ime_can_insert_text(ime, ime->active_textarea, text))
    {
        lv_event_stop_processing(event);
    }
}

static void _ime_textarea_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    lv_obj_t *textarea = lv_event_get_target(event);
    const lv_event_code_t code = lv_event_get_code(event);

    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED)
    {
        _ime_activate(ime, textarea);
    }
    else if (code == LV_EVENT_CANCEL)
    {
        app_ui_ime_hide(ime);
    }
    else if (code == LV_EVENT_VALUE_CHANGED)
    {
        _ime_limit_textarea_bytes(ime, textarea);
    }
}

static void _ime_host_size_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    if (ime == NULL || lv_event_get_code(event) != LV_EVENT_SIZE_CHANGED ||
            !ime->visible || ime->active_textarea == NULL)
    {
        return;
    }
    lv_obj_scroll_to_view_recursive(ime->active_textarea, LV_ANIM_OFF);
    if (ime->t9_expanded)
    {
        _ime_refresh_expanded(ime);
    }
}

static void _ime_background_event(lv_event_t *event)
{
    app_ui_ime_t *ime = lv_event_get_user_data(event);
    if (ime == NULL || lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }
    if (lv_event_get_target(event) == ime->page->content)
    {
        app_ui_ime_hide(ime);
    }
}

static void _ime_limit_textarea_bytes(app_ui_ime_t *ime, lv_obj_t *textarea)
{
    if (ime == NULL || textarea == NULL)
    {
        return;
    }
    app_ui_ime_binding_t *binding = _ime_find_binding(ime, textarea);
    if (binding == NULL || binding->max_bytes == 0U)
    {
        return;
    }
    const char *text = lv_textarea_get_text(textarea);
    if (text == NULL)
    {
        return;
    }
    const size_t length = strlen(text);
    if (length <= binding->max_bytes)
    {
        return;
    }
    /* Trim the edited region immediately before the cursor so an insertion
     * that exceeds the byte budget cannot silently remove the tail. */
    const uint32_t cursor = lv_textarea_get_cursor_pos(textarea);
    size_t cursor_bytes = 0U;
    uint32_t cursor_chars = 0U;
    while (cursor_chars < cursor && text[cursor_bytes] != '\0')
    {
        ++cursor_chars;
        ++cursor_bytes;
        while (text[cursor_bytes] != '\0' &&
                (((unsigned char)text[cursor_bytes] & 0xC0U) == 0x80U))
        {
            ++cursor_bytes;
        }
    }
    size_t start = cursor_bytes;
    uint32_t removed_chars = 0U;
    while (length - (cursor_bytes - start) > binding->max_bytes &&
            start > 0U)
    {
        --start;
        while (start > 0U &&
                (((unsigned char)text[start] & 0xC0U) == 0x80U))
        {
            --start;
        }
        ++removed_chars;
    }
    size_t new_len = length - (cursor_bytes - start);
    size_t suffix_offset = cursor_bytes;
    uint32_t new_cursor = cursor_chars - removed_chars;
    if (new_len > binding->max_bytes)
    {
        size_t cut = binding->max_bytes;
        while (cut > 0U && ((unsigned char)text[cut] & 0xC0U) == 0x80U)
        {
            --cut;
        }
        start = cut;
        suffix_offset = length;
        new_len = cut;
        new_cursor = LV_TEXTAREA_CURSOR_LAST;
    }
    char *trimmed = lv_malloc(new_len + 1U);
    if (trimmed == NULL)
    {
        return;
    }
    if (start > 0U)
    {
        memcpy(trimmed, text, start);
    }
    if (suffix_offset < length)
    {
        memcpy(trimmed + start, text + suffix_offset, length - suffix_offset);
    }
    trimmed[new_len] = '\0';
    lv_textarea_set_text(textarea, trimmed);
    lv_free(trimmed);
    lv_textarea_set_cursor_pos(textarea, (int32_t)new_cursor);
}

static void _ime_activate(app_ui_ime_t *ime, lv_obj_t *textarea)
{
    app_ui_ime_binding_t *binding = _ime_find_binding(ime, textarea);
    if (binding == NULL || lv_obj_has_state(textarea, LV_STATE_DISABLED))
    {
        return;
    }
    /* CLICKED is emitted even when the user taps the text area that already
     * owns the open keyboard. Keep that surface: tapping a field while the
     * number page or an uppercase page is open must not silently jump back
     * to the default page. A real field switch or a hidden keyboard is a new
     * editing context and does reset the surface. */
    const bool new_context = !ime->visible || ime->active_textarea != textarea;
    if (new_context)
    {
        if (ime->active_textarea != NULL)
        {
            _ime_t9_reset(ime);
        }
        /* A new activation is a new keyboard context. Never carry a pending
         * "return to K9" choice from a previous field or from a symbol/number
         * page into the field being activated. */
        ime->return_to_chinese = false;
        ime->surface = binding->language == APP_UI_IME_LANGUAGE_ZH ?
                       IME_SURFACE_K9 : IME_SURFACE_EN_LOWER;
        _ime_apply_en_mode(ime);
    }
    ime->active_textarea = textarea;
    _ime_update_keyboards(ime);
    if (ime->host == NULL)
    {
        return;
    }
    lv_obj_set_hidden(ime->host, false);
    ime->visible = true;
    lv_obj_update_layout(ime->page->root);
    lv_obj_scroll_to_view_recursive(textarea, LV_ANIM_OFF);
}

/* ------------------------------------------------------------------------- */
/* UI construction                                                           */
/* ------------------------------------------------------------------------- */

static bool _ime_create_grid_row(lv_obj_t *parent, size_t row,
                                 app_ui_ime_t *ime)
{
    lv_obj_t *row_object = lv_obj_create(parent);
    if (row_object == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(row_object);
    lv_obj_set_width(row_object, LV_PCT(100));
    lv_obj_set_height(row_object, 0);
    lv_obj_set_flex_grow(row_object, 1);
    lv_obj_set_flex_flow(row_object, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_object, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(row_object, 0, 0);
    lv_obj_set_style_pad_column(row_object, APP_UI_IME_ROW_GAP, 0);
    _ime_make_passive(row_object);
    const ime_k9_key_desc_t *keys[] =
    {
        row == 0U ? &s_k9_number : row == 1U ? &s_k9_4 :&s_k9_7,
        row == 0U ? &s_k9_2 : row == 1U ? &s_k9_5 :&s_k9_8,
        row == 0U ? &s_k9_3 : row == 1U ? &s_k9_6 :&s_k9_9,
        row == 0U ? &s_k9_backspace :
        row == 1U ? &s_k9_retype :&s_k9_0,
    };
    for (size_t index = 0U; index < 4U; ++index)
    {
        if (_ime_key_button_create(row_object, keys[index],
                                   _ime_k9_key_event, ime) == NULL)
        {
            return false;
        }
    }
    return true;
}

static bool _ime_k9_create(app_ui_ime_t *ime)
{
    ime->k9_pad = lv_obj_create(ime->host);
    if (ime->k9_pad == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(ime->k9_pad);
    lv_obj_set_width(ime->k9_pad, LV_PCT(100));
    lv_obj_set_height(ime->k9_pad, APP_UI_IME_K9_PAD_HEIGHT);
    lv_obj_set_flex_flow(ime->k9_pad, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ime->k9_pad, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(ime->k9_pad, 0, 0);
    lv_obj_set_style_pad_column(ime->k9_pad, APP_UI_IME_ROW_GAP, 0);
    _ime_make_passive(ime->k9_pad);

    ime->k9_rail = lv_obj_create(ime->k9_pad);
    if (ime->k9_rail == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(ime->k9_rail);
    lv_obj_set_width(ime->k9_rail, APP_UI_IME_K9_RAIL_WIDTH);
    lv_obj_set_height(ime->k9_rail, LV_PCT(100));
    lv_obj_set_flex_flow(ime->k9_rail, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ime->k9_rail, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(ime->k9_rail, 0, 0);
    lv_obj_set_style_pad_row(ime->k9_rail, APP_UI_IME_ROW_GAP, 0);
    _ime_make_passive(ime->k9_rail);
    for (size_t index = 0U; index < 4U; ++index)
    {
        lv_obj_t *button = lv_button_create(ime->k9_rail);
        if (button == NULL)
        {
            return false;
        }
        _ime_style_button(button);
        lv_obj_set_flex_flow(button, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(button, 2, 0);
        lv_obj_set_ext_click_area(button, 3);
        lv_obj_set_width(button, LV_PCT(100));
        lv_obj_set_height(button, 0);
        lv_obj_set_flex_grow(button, 1);
        lv_obj_add_event_cb(button, _ime_rail_event, LV_EVENT_CLICKED, ime);
        _ime_label_create(button, s_k9_punctuation[index].value,
                          app_ui_font(APP_THEME_FONT_SMALL),
                          lv_color_hex(APP_UI_COLOR_TEXT));
        ime->k9_rail_buttons[index] = button;
    }

    lv_obj_t *grid = lv_obj_create(ime->k9_pad);
    if (grid == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(grid);
    lv_obj_set_width(grid, 0);
    lv_obj_set_height(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_row(grid, APP_UI_IME_ROW_GAP, 0);
    _ime_make_passive(grid);
    for (size_t row = 0U; row < APP_UI_IME_K9_ROWS; ++row)
    {
        if (!_ime_create_grid_row(grid, row, ime))
        {
            return false;
        }
    }

    ime->k9_bottom_bar = lv_obj_create(ime->host);
    if (ime->k9_bottom_bar == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(ime->k9_bottom_bar);
    lv_obj_set_width(ime->k9_bottom_bar, LV_PCT(100));
    lv_obj_set_height(ime->k9_bottom_bar, APP_UI_IME_K9_BOTTOM_HEIGHT);
    lv_obj_set_flex_flow(ime->k9_bottom_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ime->k9_bottom_bar, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(ime->k9_bottom_bar, 0, 0);
    lv_obj_set_style_pad_column(ime->k9_bottom_bar, APP_UI_IME_ROW_GAP, 0);
    _ime_make_passive(ime->k9_bottom_bar);
    const ime_k9_key_desc_t *bottom[] =
    {
        &s_k9_bottom_language,
        &s_k9_bottom_symbol,
        &s_k9_bottom_left,
        &s_k9_bottom_space,
        &s_k9_bottom_right,
        &s_k9_bottom_ok,
    };
    for (size_t index = 0U; index < 6U; ++index)
    {
        lv_obj_t *button = _ime_key_button_create(ime->k9_bottom_bar,
            bottom[index],
            _ime_k9_key_event, ime);
        if (button == NULL)
        {
            return false;
        }
        if (bottom[index] == &s_k9_bottom_language)
        {
            ime->k9_language_button = button;
        }
        else if (bottom[index] == &s_k9_bottom_ok)
        {
            ime->k9_ok_button = button;
        }
    }
    return true;
}

static bool _ime_candidate_ui_create(app_ui_ime_t *ime)
{
    ime->composition_bar = lv_obj_create(ime->host);
    if (ime->composition_bar == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(ime->composition_bar);
    lv_obj_set_width(ime->composition_bar, LV_PCT(100));
    lv_obj_set_height(ime->composition_bar, APP_UI_IME_COMPOSITION_HEIGHT);
    lv_obj_set_flex_flow(ime->composition_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ime->composition_bar, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_left(ime->composition_bar, 8, 0);
    lv_obj_set_style_pad_right(ime->composition_bar, 8, 0);
    lv_obj_set_style_pad_top(ime->composition_bar, 0, 0);
    lv_obj_set_style_pad_bottom(ime->composition_bar, 0, 0);
    lv_obj_set_style_bg_color(ime->composition_bar,
                              lv_color_hex(APP_UI_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(ime->composition_bar, LV_OPA_COVER, 0);
    _ime_make_passive(ime->composition_bar);
    ime->composition_label = _ime_label_create(ime->composition_bar, "",
        app_ui_font(APP_THEME_FONT_SMALL),
        lv_color_hex(APP_UI_COLOR_RAIN));
    if (ime->composition_label == NULL)
    {
        return false;
    }
    lv_obj_set_hidden(ime->composition_bar, true);

    ime->candidate_bar = lv_obj_create(ime->host);
    if (ime->candidate_bar == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(ime->candidate_bar);
    lv_obj_set_width(ime->candidate_bar, LV_PCT(100));
    lv_obj_set_height(ime->candidate_bar, APP_UI_IME_CANDIDATE_HEIGHT);
    lv_obj_set_flex_flow(ime->candidate_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ime->candidate_bar, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(ime->candidate_bar, 4, 0);
    lv_obj_set_style_pad_column(ime->candidate_bar, 4, 0);
    lv_obj_set_style_bg_color(ime->candidate_bar,
                              lv_color_hex(APP_UI_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(ime->candidate_bar, LV_OPA_COVER, 0);
    _ime_make_passive(ime->candidate_bar);
    for (size_t index = 0U; index < APP_UI_IME_CANDIDATE_COLUMNS; ++index)
    {
        ime->candidate_buttons[index] = _ime_candidate_button_create(
                                            ime->candidate_bar,
                                            _ime_candidate_event, ime);
        if (ime->candidate_buttons[index] == NULL)
        {
            return false;
        }
    }
    ime->candidate_expand_button = lv_button_create(ime->candidate_bar);
    if (ime->candidate_expand_button == NULL)
    {
        return false;
    }
    _ime_style_button(ime->candidate_expand_button);
    lv_obj_set_ext_click_area(ime->candidate_expand_button, 6);
    lv_obj_set_width(ime->candidate_expand_button, 32);
    lv_obj_set_height(ime->candidate_expand_button,
                      APP_UI_IME_CANDIDATE_HEIGHT - 8);
    lv_obj_add_event_cb(ime->candidate_expand_button,
                        _ime_candidate_expand_event, LV_EVENT_CLICKED, ime);
    _ime_label_create(ime->candidate_expand_button, LV_SYMBOL_DOWN,
                      LV_FONT_DEFAULT, lv_color_hex(APP_UI_COLOR_TEXT));
    lv_obj_set_hidden(ime->candidate_bar, true);

    ime->candidate_expanded = lv_obj_create(ime->page->root);
    if (ime->candidate_expanded == NULL)
    {
        return false;
    }
    lv_obj_set_width(ime->candidate_expanded, LV_PCT(100));
    lv_obj_set_height(ime->candidate_expanded,
                      APP_UI_IME_CANDIDATE_HEIGHT * 4U + 12U);
    lv_obj_set_style_bg_color(ime->candidate_expanded,
                              lv_color_hex(APP_UI_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(ime->candidate_expanded, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ime->candidate_expanded, 1, 0);
    lv_obj_set_style_border_color(ime->candidate_expanded,
                                  lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
    lv_obj_set_style_radius(ime->candidate_expanded, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_pad_all(ime->candidate_expanded, 6, 0);
    lv_obj_set_style_pad_row(ime->candidate_expanded, 4, 0);
    lv_obj_set_flex_flow(ime->candidate_expanded, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_ignore_layout(ime->candidate_expanded, true);
    lv_obj_set_floating(ime->candidate_expanded, true);
    _ime_make_passive(ime->candidate_expanded);
    /* The panel must swallow taps over the keypad, but it is not a scroller. */
    lv_obj_set_clickable(ime->candidate_expanded, true);
    for (size_t row = 0U; row < APP_UI_IME_CANDIDATE_ROWS; ++row)
    {
        lv_obj_t *row_object = lv_obj_create(ime->candidate_expanded);
        if (row_object == NULL)
        {
            return false;
        }
        lv_obj_remove_style_all(row_object);
        lv_obj_set_width(row_object, LV_PCT(100));
        lv_obj_set_height(row_object, 0);
        lv_obj_set_flex_grow(row_object, 1);
        lv_obj_set_flex_flow(row_object, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row_object, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(row_object, 0, 0);
        lv_obj_set_style_pad_column(row_object, 4, 0);
        _ime_make_passive(row_object);
        for (size_t column = 0U; column < APP_UI_IME_CANDIDATE_COLUMNS;
                ++column)
        {
            const size_t index = row * APP_UI_IME_CANDIDATE_COLUMNS + column;
            ime->candidate_expanded_buttons[index] =
                _ime_candidate_button_create(row_object,
                                             _ime_candidate_expanded_event,
                                             ime);
            if (ime->candidate_expanded_buttons[index] == NULL)
            {
                return false;
            }
        }
    }
    lv_obj_t *page_row = lv_obj_create(ime->candidate_expanded);
    if (page_row == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(page_row);
    lv_obj_set_width(page_row, LV_PCT(100));
    lv_obj_set_height(page_row, APP_UI_IME_CANDIDATE_HEIGHT - 8);
    lv_obj_set_flex_flow(page_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(page_row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(page_row, 0, 0);
    _ime_make_passive(page_row);
    ime->candidate_expanded_prev = lv_button_create(page_row);
    ime->candidate_expanded_status = _ime_label_create(page_row, "",
        app_ui_font(APP_THEME_FONT_SMALL),
        lv_color_hex(APP_UI_COLOR_MUTED));
    ime->candidate_expanded_next = lv_button_create(page_row);
    if (ime->candidate_expanded_prev == NULL ||
            ime->candidate_expanded_next == NULL ||
            ime->candidate_expanded_status == NULL)
    {
        return false;
    }
    _ime_style_button(ime->candidate_expanded_prev);
    _ime_style_button(ime->candidate_expanded_next);
    lv_obj_set_ext_click_area(ime->candidate_expanded_prev, 6);
    lv_obj_set_ext_click_area(ime->candidate_expanded_next, 6);
    lv_obj_set_width(ime->candidate_expanded_prev, 72);
    lv_obj_set_width(ime->candidate_expanded_next, 72);
    lv_obj_set_height(ime->candidate_expanded_prev, 32);
    lv_obj_set_height(ime->candidate_expanded_next, 32);
    lv_obj_set_user_data(ime->candidate_expanded_prev, (void *)(uintptr_t)1U);
    lv_obj_set_user_data(ime->candidate_expanded_next, (void *)(uintptr_t)2U);
    lv_obj_add_event_cb(ime->candidate_expanded_prev,
                        _ime_candidate_expanded_page_event,
                        LV_EVENT_CLICKED, ime);
    lv_obj_add_event_cb(ime->candidate_expanded_next,
                        _ime_candidate_expanded_page_event,
                        LV_EVENT_CLICKED, ime);
    _ime_label_create(ime->candidate_expanded_prev, "上一页",
                      app_ui_font(APP_THEME_FONT_SMALL),
                      lv_color_hex(APP_UI_COLOR_TEXT));
    _ime_label_create(ime->candidate_expanded_next, "下一页",
                      app_ui_font(APP_THEME_FONT_SMALL),
                      lv_color_hex(APP_UI_COLOR_TEXT));
    lv_obj_set_hidden(ime->candidate_expanded, true);
    return true;
}

static lv_obj_t *_ime_symbol_key_button_create(lv_obj_t *parent,
        const char *text, app_ui_ime_t *ime)
{
    lv_obj_t *button = lv_button_create(parent);
    if (button == NULL)
    {
        return NULL;
    }
    _ime_style_button(button);
    lv_obj_set_ext_click_area(button, 2);
    lv_obj_set_width(button, 0);
    lv_obj_set_height(button, LV_PCT(100));
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_add_event_cb(button, _ime_symbol_key_event,
                        LV_EVENT_CLICKED, ime);
    _ime_label_create(button, text, app_ui_font(APP_THEME_FONT_SMALL),
                      lv_color_hex(APP_UI_COLOR_TEXT));
    return button;
}

static lv_obj_t *_ime_symbol_action_button_create(lv_obj_t *parent,
        const char *text, const lv_font_t *font, int32_t width,
        app_ui_ime_t *ime)
{
    lv_obj_t *button = lv_button_create(parent);
    if (button == NULL)
    {
        return NULL;
    }
    _ime_style_button(button);
    lv_obj_set_width(button, width);
    lv_obj_set_height(button, LV_PCT(100));
    if (width <= 0)
    {
        lv_obj_set_flex_grow(button, 1);
    }
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_add_event_cb(button, _ime_symbol_action_event,
                        LV_EVENT_CLICKED, ime);
    _ime_label_create(button, text, font, lv_color_hex(APP_UI_COLOR_TEXT));
    return button;
}

static bool _ime_symbol_page_create(app_ui_ime_t *ime)
{
    ime->symbol_page = lv_obj_create(ime->host);
    if (ime->symbol_page == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(ime->symbol_page);
    lv_obj_set_width(ime->symbol_page, LV_PCT(100));
    lv_obj_set_height(ime->symbol_page, APP_UI_IME_KEY_HEIGHT);
    lv_obj_set_flex_flow(ime->symbol_page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ime->symbol_page, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(ime->symbol_page, 4, 0);
    lv_obj_set_style_pad_gap(ime->symbol_page, 4, 0);
    lv_obj_set_style_bg_color(ime->symbol_page,
                              lv_color_hex(APP_UI_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(ime->symbol_page, LV_OPA_COVER, 0);
    _ime_make_passive(ime->symbol_page);
    lv_obj_set_hidden(ime->symbol_page, true);

    lv_obj_t *scroll = lv_obj_create(ime->symbol_page);
    if (scroll == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(scroll);
    lv_obj_set_width(scroll, LV_PCT(100));
    lv_obj_set_height(scroll, 0);
    lv_obj_set_flex_grow(scroll, 1);
    lv_obj_set_flex_flow(scroll, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(scroll, true);
    lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_pad_all(scroll, 0, 0);
    lv_obj_set_style_pad_right(scroll, 6, 0);
    lv_obj_set_style_pad_gap(scroll, 4, 0);
    lv_obj_set_style_bg_opa(scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(scroll, 0, 0);
    lv_obj_set_style_width(scroll, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(scroll, lv_color_hex(APP_UI_COLOR_FAINT),
                              LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(scroll, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(scroll, 2, LV_PART_SCROLLBAR);
    lv_obj_set_clickable(scroll, true);

    for (size_t row = 0U; row < APP_UI_IME_SYMBOL_ROWS; ++row)
    {
        lv_obj_t *row_object = lv_obj_create(scroll);
        if (row_object == NULL)
        {
            return false;
        }
        lv_obj_remove_style_all(row_object);
        lv_obj_set_width(row_object, LV_PCT(100));
        lv_obj_set_height(row_object, APP_UI_IME_SYMBOL_BUTTON_HEIGHT);
        lv_obj_set_flex_flow(row_object, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row_object, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(row_object, 0, 0);
        lv_obj_set_style_pad_column(row_object, 4, 0);
        _ime_make_passive(row_object);
        for (size_t column = 0U; column < APP_UI_IME_SYMBOL_COLUMNS; ++column)
        {
            if (_ime_symbol_key_button_create(row_object,
                                              s_ime_symbols[row][column],
                                              ime) == NULL)
            {
                return false;
            }
        }
    }

    lv_obj_t *bottom = lv_obj_create(ime->symbol_page);
    if (bottom == NULL)
    {
        return false;
    }
    lv_obj_remove_style_all(bottom);
    lv_obj_set_width(bottom, LV_PCT(100));
    lv_obj_set_height(bottom, APP_UI_IME_K9_BOTTOM_HEIGHT);
    lv_obj_set_flex_flow(bottom, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bottom, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(bottom, 0, 0);
    lv_obj_set_style_pad_column(bottom, 4, 0);
    _ime_make_passive(bottom);
    if (_ime_symbol_action_button_create(bottom, "ABC",
                                         app_ui_font(APP_THEME_FONT_SMALL),
                                         56, ime) == NULL ||
            _ime_symbol_action_button_create(bottom, "123",
                    app_ui_font(APP_THEME_FONT_SMALL),
                    56, ime) == NULL ||
            _ime_symbol_action_button_create(bottom, "空格",
                    app_ui_font(APP_THEME_FONT_SMALL),
                    0, ime) == NULL ||
            _ime_symbol_action_button_create(bottom, LV_SYMBOL_BACKSPACE,
                    LV_FONT_DEFAULT, 56, ime) == NULL)
    {
        return false;
    }
    ime->symbol_ok_button = _ime_symbol_action_button_create(bottom,
        LV_SYMBOL_OK, LV_FONT_DEFAULT, 56, ime);
    if (ime->symbol_ok_button == NULL)
    {
        return false;
    }
    return true;
}

static esp_err_t _ime_create_english(app_ui_ime_t *ime)
{
    ime->en_keyboard = lv_keyboard_create(ime->host);
    if (ime->en_keyboard == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    lv_obj_set_width(ime->en_keyboard, LV_PCT(100));
    lv_obj_set_height(ime->en_keyboard, APP_UI_IME_KEY_HEIGHT);
    lv_obj_set_scrollable(ime->en_keyboard, false);
    lv_obj_set_scroll_elastic(ime->en_keyboard, false);
    lv_obj_set_scroll_momentum(ime->en_keyboard, false);
    _ime_english_maps_install(ime->en_keyboard);
    _ime_style_keyboard(ime->en_keyboard);
    (void)lv_obj_remove_event_cb(ime->en_keyboard,
                                 lv_keyboard_def_event_cb);
    lv_obj_add_event_cb(ime->en_keyboard, _ime_en_key_event,
                        LV_EVENT_VALUE_CHANGED, ime);
    lv_obj_add_event_cb(ime->en_keyboard, lv_keyboard_def_event_cb,
                        LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_set_hidden(ime->en_keyboard, true);
    return ESP_OK;
}

static esp_err_t _ime_language_overlay_create(app_ui_ime_t *ime)
{
    ime->language_button = lv_button_create(ime->host);
    if (ime->language_button == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    _ime_style_button(ime->language_button);
    lv_obj_set_width(ime->language_button, LV_PCT(16));
    lv_obj_set_height(ime->language_button, APP_UI_IME_LANGUAGE_KEY_HEIGHT);
    lv_obj_set_ignore_layout(ime->language_button, true);
    lv_obj_set_floating(ime->language_button, true);
    lv_obj_align(ime->language_button, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_add_event_cb(ime->language_button, _ime_language_event,
                        LV_EVENT_CLICKED, ime);
    _ime_label_create(ime->language_button, "中",
                      app_ui_font(APP_THEME_FONT_SMALL),
                      lv_color_hex(APP_UI_COLOR_TEXT));
    lv_obj_set_hidden(ime->language_button, true);
    return ESP_OK;
}

esp_err_t app_ui_ime_create(app_ui_page_t *page, app_ui_ime_t *ime)
{
    if (page == NULL || page->root == NULL || ime == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    memset(ime, 0, sizeof(*ime));
    ime->page = page;

    ime->host = lv_obj_create(page->root);
    if (ime->host == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    lv_obj_remove_style_all(ime->host);
    lv_obj_set_width(ime->host, LV_PCT(100));
    lv_obj_set_height(ime->host, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(ime->host, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ime->host, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_gap(ime->host, APP_UI_IME_ROW_GAP, 0);
    lv_obj_set_style_bg_color(ime->host, lv_color_hex(APP_UI_COLOR_SHEET), 0);
    lv_obj_set_style_bg_opa(ime->host, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ime->host, 1, 0);
    lv_obj_set_style_border_side(ime->host, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(ime->host,
                                  lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
    _ime_make_passive(ime->host);
    lv_obj_set_hidden(ime->host, true);
    lv_obj_add_event_cb(ime->host, _ime_host_size_event,
                        LV_EVENT_SIZE_CHANGED, ime);
    if (ime->page->content != NULL)
    {
        lv_obj_add_event_cb(ime->page->content, _ime_background_event,
                            LV_EVENT_CLICKED, ime);
    }
    if (!_ime_candidate_ui_create(ime) || !_ime_k9_create(ime) ||
            _ime_create_english(ime) != ESP_OK ||
            !_ime_symbol_page_create(ime) ||
            _ime_language_overlay_create(ime) != ESP_OK)
    {
        app_ui_ime_destroy(ime);
        return ESP_ERR_NO_MEM;
    }
    _ime_update_keyboards(ime);
    return ESP_OK;
}

lv_obj_t *app_ui_ime_add_textarea(app_ui_ime_t *ime, lv_obj_t *parent,
                                  const app_ui_ime_textarea_config_t *config)
{
    if (ime == NULL || ime->host == NULL || parent == NULL || config == NULL ||
            ime->binding_count >= APP_UI_IME_MAX_TEXTAREAS)
    {
        return NULL;
    }
    lv_obj_t *textarea = lv_textarea_create(parent);
    if (textarea == NULL)
    {
        return NULL;
    }
    _ime_style_textarea(textarea);
    lv_textarea_set_one_line(textarea, !config->multiline);
    if (!config->multiline)
    {
        lv_obj_set_width(textarea, LV_PCT(100));
        lv_obj_set_height(textarea, APP_UI_ROW_HEIGHT);
    }
    if (config->max_length > 0U)
    {
        lv_textarea_set_max_length(textarea, config->max_length);
    }
    if (config->password)
    {
        lv_textarea_set_password_mode(textarea, true);
        lv_textarea_set_password_show_time(textarea, 1500U);
    }
    if (config->placeholder != NULL)
    {
        lv_textarea_set_placeholder_text(textarea, config->placeholder);
    }

    app_ui_ime_binding_t *binding = &ime->bindings[ime->binding_count++];
    binding->textarea = textarea;
    binding->allow_chinese = config->allow_chinese;
    binding->enter_newline = config->enter_newline;
    binding->max_bytes = config->max_bytes;
    binding->language = config->allow_chinese ? config->default_language :
                        APP_UI_IME_LANGUAGE_EN;
    if (config->initial_text != NULL)
    {
        lv_textarea_set_text(textarea, config->initial_text);
        _ime_limit_textarea_bytes(ime, textarea);
    }
    lv_obj_add_event_cb(textarea, _ime_textarea_event, LV_EVENT_ALL, ime);
    return textarea;
}

void app_ui_ime_show_for(app_ui_ime_t *ime, lv_obj_t *textarea)
{
    if (ime == NULL || textarea == NULL)
    {
        return;
    }
    _ime_activate(ime, textarea);
}

bool app_ui_ime_commit(app_ui_ime_t *ime)
{
    if (ime == NULL || ime->t9_digit_count == 0U)
    {
        return true;
    }
    return _ime_commit_candidate_index(ime, 0U);
}

size_t app_ui_ime_pending_commit_bytes(const app_ui_ime_t *ime)
{
    if (ime == NULL || ime->t9_digit_count == 0U)
    {
        return 0U;
    }
    char character[8];
    if (!_ime_text_char_at(ime->t9_candidates, 0U, character,
                           sizeof(character)))
    {
        return 0U;
    }
    return strlen(character);
}

void app_ui_ime_hide(app_ui_ime_t *ime)
{
    if (ime == NULL)
    {
        return;
    }
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    if (binding != NULL)
    {
        binding->language = ime->language_zh ? APP_UI_IME_LANGUAGE_ZH :
                            APP_UI_IME_LANGUAGE_EN;
    }
    _ime_t9_reset(ime);
    if (ime->en_keyboard != NULL)
    {
        lv_keyboard_set_textarea(ime->en_keyboard, NULL);
    }
    if (ime->host != NULL)
    {
        lv_obj_set_hidden(ime->host, true);
    }
    if (ime->language_button != NULL)
    {
        lv_obj_set_hidden(ime->language_button, true);
    }
    ime->active_textarea = NULL;
    ime->visible = false;
    ime->return_to_chinese = false;
}

void app_ui_ime_pause(app_ui_ime_t *ime)
{
    app_ui_ime_hide(ime);
}

void app_ui_ime_set_language(app_ui_ime_t *ime,
                             app_ui_ime_language_t language)
{
    app_ui_ime_binding_t *binding = _ime_active_binding(ime);
    if (binding == NULL || !binding->allow_chinese)
    {
        return;
    }
    if (!_ime_commit_or_clear(ime))
    {
        return;
    }
    _ime_set_surface(ime, language == APP_UI_IME_LANGUAGE_ZH ?
                     IME_SURFACE_K9 : IME_SURFACE_EN_LOWER);
}

void app_ui_ime_destroy(app_ui_ime_t *ime)
{
    if (ime == NULL)
    {
        return;
    }
    for (size_t index = 0U; index < ime->binding_count; ++index)
    {
        lv_obj_t *textarea = ime->bindings[index].textarea;
        if (textarea != NULL)
        {
            lv_obj_remove_event_cb_with_user_data(textarea,
                                                  _ime_textarea_event, ime);
        }
    }
    if (ime->page != NULL && ime->page->content != NULL)
    {
        lv_obj_remove_event_cb_with_user_data(ime->page->content,
                                              _ime_background_event, ime);
    }
    if (ime->candidate_expanded != NULL)
    {
        lv_obj_delete(ime->candidate_expanded);
        ime->candidate_expanded = NULL;
    }
    if (ime->host != NULL)
    {
        lv_obj_delete(ime->host);
        ime->host = NULL;
    }
    memset(ime, 0, sizeof(*ime));
}
