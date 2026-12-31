/** @file Minimal LVGL API model used by application host tests. */
#ifndef __APPS_HOST_LVGL_H__
#define __APPS_HOST_LVGL_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Opaque fake LVGL object. */
typedef struct lv_obj_t lv_obj_t;
/** @brief Opaque fake LVGL event. */
typedef struct lv_event_t lv_event_t;
/** @brief Fake LVGL font object. */
typedef struct lv_font_t
{
    uint8_t marker;
} lv_font_t;
/** @brief Measure one glyph's advance (defined by the text-wrapping test). */
/** @brief Fake line height for single-line value bounds. */
static inline int32_t lv_font_get_line_height(const lv_font_t *font)
{
    (void)font;
    return 28;
}
int32_t lv_font_get_glyph_width(const lv_font_t *font, uint32_t letter,
                                uint32_t letter_next);
typedef struct lv_image_dsc_t
{
    uint32_t marker;
    struct
    {
        uint32_t w;
    } header;
} lv_image_dsc_t;
/** @brief Opaque fake LVGL style. */
typedef struct lv_style_t
{
    uint32_t marker;
} lv_style_t;

typedef uint32_t lv_color_t;
typedef uint8_t lv_opa_t;
typedef int32_t lv_event_code_t;
/** @brief Fake LVGL event callback. */
typedef void (*lv_event_cb_t)(lv_event_t *event);

/** @brief Minimal LVGL result values used by draw-buffer declarations. */
typedef enum
{
    LV_RESULT_OK = 0,
    LV_RESULT_INVALID,
} lv_result_t;

/** @brief Minimal fake LVGL draw buffer exposed by recent tasks. */
typedef struct lv_draw_buf
{
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t color_format;
    uint32_t data_size;
    const void *data;
} lv_draw_buf_t;

#define LV_ALIGN_CENTER             0x7FFF
typedef int lv_text_align_t;

#define LV_ALIGN_TOP_LEFT           0
#define LV_ALIGN_TOP_RIGHT          9
#define LV_ALIGN_TOP_MID            5
#define LV_ALIGN_BOTTOM_RIGHT       6
#define LV_ALIGN_BOTTOM_MID          7
#define LV_ALIGN_BOTTOM_LEFT        4
#define LV_IMAGE_ALIGN_COVER        12
#define LV_DIR_NONE                 0
#define LV_DIR_VER                  1
/* Mirrors the LVGL 9.6 enum: production code that registers LV_EVENT_ALL and
 * discriminates inside one callback is exercised with the real codes. */
#define LV_EVENT_ALL                0
#define LV_EVENT_PREPROCESS         0x8000
#define LV_EVENT_PRESSED            1
#define LV_EVENT_PRESSING           2
#define LV_EVENT_PRESS_LOST         3
#define LV_EVENT_SHORT_CLICKED      4
#define LV_EVENT_SINGLE_CLICKED     5
#define LV_EVENT_DOUBLE_CLICKED     6
#define LV_EVENT_TRIPLE_CLICKED     7
#define LV_EVENT_LONG_PRESSED       8
#define LV_EVENT_LONG_PRESSED_REPEAT 9
#define LV_EVENT_CLICKED            10
#define LV_EVENT_RELEASED           11
#define LV_EVENT_VALUE_CHANGED      12
#define LV_EVENT_FOCUSED            13
#define LV_EVENT_INDEV_RESET        14
#define LV_EVENT_READY              15
#define LV_EVENT_CANCEL             16
#define LV_EVENT_DELETE             17
#define LV_EVENT_SIZE_CHANGED       18
#define LV_FLEX_ALIGN_CENTER        1
#define LV_FLEX_ALIGN_SPACE_BETWEEN 2
#define LV_FLEX_ALIGN_START         0
#define LV_FLEX_ALIGN_END           3
#define LV_FLEX_ALIGN_SPACE_EVENLY  4
#define LV_FLEX_FLOW_COLUMN         0
#define LV_FLEX_FLOW_ROW            1
#define LV_FLEX_FLOW_ROW_WRAP       2
#define LV_FONT_DEFAULT             ((const lv_font_t *)0)
#define LV_LABEL_LONG_DOT            0
#define LV_LABEL_LONG_WRAP           1
#define LV_LABEL_LONG_SCROLL_CIRCULAR 2
#define LV_LABEL_LONG_CLIP            3
#define LV_LABEL_LONG_SCROLL          4
#define LV_OBJ_FLAG_SCROLLABLE       1
#define LV_OBJ_FLAG_CLICKABLE        2
#define LV_OBJ_FLAG_CLICK_FOCUSABLE  4
#define LV_OBJ_FLAG_GESTURE_BUBBLE   8
#define LV_OBJ_FLAG_SCROLL_CHAIN     16
#define LV_OBJ_FLAG_SCROLL_ELASTIC   32
#define LV_OBJ_FLAG_SCROLL_MOMENTUM  64
#define LV_OBJ_FLAG_HIDDEN            128
#define LV_OBJ_FLAG_PRESS_LOCK        256
#define LV_OBJ_FLAG_IGNORE_LAYOUT     512
#define LV_OBJ_FLAG_FLOATING          1024
#define LV_OPA_COVER                 255
#define LV_OPA_40                    102
#define LV_OPA_60                    153
#define LV_OPA_80                    204
#define LV_OPA_TRANSP                  0
#define LV_PART_MAIN                   0
#define LV_PART_INDICATOR              1
#define LV_PART_KNOB                   2
#define LV_PART_SCROLLBAR              3
#define LV_PART_SELECTED               4
#define LV_PART_CURSOR                 5
#define LV_PART_ITEMS                  6
#define LV_PART_TEXTAREA_PLACEHOLDER   7
#define LV_SCROLLBAR_MODE_OFF        2
#define LV_SCROLLBAR_MODE_AUTO       0
#define LV_SIZE_CONTENT              (-1)
/** @brief Fake heap allocation used by the IME byte limiter. */
void *lv_malloc(size_t size);
/** @brief Release a fake heap allocation. */
void lv_free(void *memory);
#define LV_RADIUS_CIRCLE             0x7FFF
#define LV_BORDER_SIDE_TOP           0x02
#define LV_STATE_DEFAULT             0
#define LV_STATE_DISABLED            2
#define LV_STATE_PRESSED             1
#define LV_STATE_CHECKED             4
#define LV_TEXT_ALIGN_LEFT           2
#define LV_TEXT_ALIGN_CENTER         0
#define LV_TEXT_ALIGN_RIGHT          1
#define LV_PCT(value)                (value)
#define LV_SYMBOL_UP    "up"
#define LV_SYMBOL_EYE_OPEN    "eye_open"
#define LV_SYMBOL_EYE_CLOSE    "eye_close"
#define LV_SYMBOL_LEFT              "left"
#define LV_SYMBOL_RIGHT             "right"
#define LV_SYMBOL_TRASH             "trash"
#define LV_SYMBOL_WIFI              "wifi"
#define LV_SYMBOL_BLUETOOTH         "bluetooth"
#define LV_SYMBOL_BATTERY_FULL      "battery"
#define LV_SYMBOL_GPS               "weather"
#define LV_SYMBOL_BELL              "clock"
#define LV_SYMBOL_AUDIO             "audio"
#define LV_SYMBOL_SETTINGS          "settings"
#define LV_SYMBOL_LIST              "list"
#define LV_SYMBOL_IMAGE             "image"
#define LV_SYMBOL_DIRECTORY         "directory"
#define LV_SYMBOL_FILE              "file"
#define LV_SYMBOL_REFRESH           "refresh"
#define LV_SYMBOL_CLOSE             "close"
#define LV_SYMBOL_WARNING           "warning"
#define LV_SYMBOL_OK                "ok"
#define LV_SYMBOL_SD_CARD           "sdcard"
#define LV_SYMBOL_HOME              "home"
#define LV_SYMBOL_POWER             "power"
#define LV_SYMBOL_PLAY              "play"
#define LV_SYMBOL_PAUSE             "pause"
#define LV_SYMBOL_PREV              "previous"
#define LV_SYMBOL_NEXT              "next"
#define LV_SYMBOL_SHUFFLE           "shuffle"
#define LV_SYMBOL_LOOP              "loop"
#define LV_SYMBOL_STOP              "stop"
#define LV_SYMBOL_PLUS              "plus"
#define LV_SYMBOL_MINUS             "minus"
#define LV_SYMBOL_EDIT              "edit"
#define LV_SYMBOL_SAVE              "save"
#define LV_SYMBOL_DOWNLOAD          "download"
#define LV_SYMBOL_UPLOAD            "upload"
#define LV_SYMBOL_NEW_LINE          "\n"
#define LV_SYMBOL_DUMMY             " "
#define LV_SYMBOL_KEYBOARD          "keyboard"
#define LV_SYMBOL_BACKSPACE         "backspace"
#define LV_SYMBOL_DOWN              "down"

#define LV_BUTTONMATRIX_BUTTON_NONE 0xFFFFU
typedef enum
{
    LV_BUTTONMATRIX_CTRL_WIDTH_1 = 1,
    LV_BUTTONMATRIX_CTRL_WIDTH_4 = 4,
    LV_BUTTONMATRIX_CTRL_WIDTH_5 = 5,
    LV_BUTTONMATRIX_CTRL_WIDTH_6 = 6,
    LV_BUTTONMATRIX_CTRL_WIDTH_7 = 7,
    LV_BUTTONMATRIX_CTRL_WIDTH_10 = 10,
} lv_buttonmatrix_ctrl_t;
#define LV_BUTTONMATRIX_CTRL_NO_REPEAT  0x0020U
#define LV_BUTTONMATRIX_CTRL_CHECKED    0x0100U
#define LV_BUTTONMATRIX_CTRL_CLICK_TRIG 0x0200U
#define LV_BUTTONMATRIX_CTRL_POPOVER    0x0400U
#define LV_KEYBOARD_CTRL_BUTTON_FLAGS \
    (LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | \
     LV_BUTTONMATRIX_CTRL_CHECKED)
typedef enum
{
    LV_KEYBOARD_MODE_TEXT_LOWER = 0,
    LV_KEYBOARD_MODE_TEXT_UPPER,
    LV_KEYBOARD_MODE_SPECIAL,
    LV_KEYBOARD_MODE_NUMBER,
} lv_keyboard_mode_t;

/** @brief Create a fake generic object. */
lv_obj_t *lv_obj_create(lv_obj_t *parent);
/** @brief Create a fake button. */
lv_obj_t *lv_button_create(lv_obj_t *parent);
/** @brief Create a fake label. */
lv_obj_t *lv_label_create(lv_obj_t *parent);
/** @brief Create a fake image. */
lv_obj_t *lv_image_create(lv_obj_t *parent);
/** @brief Create a fake progress bar. */
lv_obj_t *lv_bar_create(lv_obj_t *parent);
/** @brief Create a fake slider. */
lv_obj_t *lv_slider_create(lv_obj_t *parent);
/** @brief Create a fake arc. */
lv_obj_t *lv_arc_create(lv_obj_t *parent);
/** @brief Create a fake switch. */
lv_obj_t *lv_switch_create(lv_obj_t *parent);
/** @brief Set fake arc background angles. */
void lv_arc_set_bg_angles(lv_obj_t *object, int32_t start, int32_t end);
/** @brief Set fake arc indicator angles. */
void lv_arc_set_angles(lv_obj_t *object, int32_t start, int32_t end);
/** @brief Set fake arc rotation. */
void lv_arc_set_rotation(lv_obj_t *object, int32_t rotation);
/** @brief Create a fake text area. */
lv_obj_t *lv_textarea_create(lv_obj_t *parent);
/** @brief Create a fake keyboard. */
lv_obj_t *lv_keyboard_create(lv_obj_t *parent);
/** @brief Default LVGL keyboard event handler (stub in host tests). */
void lv_keyboard_def_event_cb(lv_event_t *event);
/** @brief Configure one keyboard map. */
void lv_keyboard_set_map(lv_obj_t *keyboard, lv_keyboard_mode_t mode,
                         const char *const map[],
                         const lv_buttonmatrix_ctrl_t ctrl_map[]);
/** @brief Set the fake keyboard mode. */
void lv_keyboard_set_mode(lv_obj_t *keyboard, lv_keyboard_mode_t mode);
/** @brief Set the text area owned by a fake keyboard. */
void lv_keyboard_set_textarea(lv_obj_t *keyboard, lv_obj_t *textarea);
/** @brief Return the fake button matrix's selected button. */
uint32_t lv_buttonmatrix_get_selected_button(const lv_obj_t *object);
/** @brief Return one fake button matrix caption. */
const char *lv_buttonmatrix_get_button_text(const lv_obj_t *object,
        uint32_t button);
/** @brief Set fake text area text. */
void lv_textarea_set_text(lv_obj_t *textarea, const char *text);
/** @brief Return fake text area text. */
const char *lv_textarea_get_text(const lv_obj_t *textarea);
#define LV_TEXTAREA_CURSOR_LAST (0x7FFFU)
/** @brief Append fake text area text. */
void lv_textarea_add_text(lv_obj_t *textarea, const char *text);
/** @brief Set fake textarea cursor position. */
void lv_textarea_set_cursor_pos(lv_obj_t *textarea, int32_t pos);
/** @brief Return fake textarea cursor position. */
uint32_t lv_textarea_get_cursor_pos(const lv_obj_t *textarea);
/** @brief Delete one character from a fake text area. */
void lv_textarea_delete_char(lv_obj_t *textarea);
/** @brief Move the fake textarea cursor left. */
void lv_textarea_cursor_left(lv_obj_t *textarea);
/** @brief Move the fake textarea cursor right. */
void lv_textarea_cursor_right(lv_obj_t *textarea);
/** @brief Configure one-line mode on a fake text area. */
void lv_textarea_set_one_line(lv_obj_t *textarea, bool one_line);
/** @brief Configure max length on a fake text area. */
void lv_textarea_set_max_length(lv_obj_t *textarea, uint32_t length);
/** @brief Configure password mode on a fake text area. */
void lv_textarea_set_password_mode(lv_obj_t *textarea, bool enabled);
/** @brief Configure password show time on a fake text area. */
void lv_textarea_set_password_show_time(lv_obj_t *textarea, uint32_t time);
/** @brief Configure placeholder text on a fake text area. */
void lv_textarea_set_placeholder_text(lv_obj_t *textarea, const char *text);
/** @brief Remove a fake style selector. */
void lv_obj_remove_style(lv_obj_t *object, void *style, int selector);
/** @brief Set a fake image source. */
void lv_image_set_src(lv_obj_t *object, const lv_image_dsc_t *source);
/** @brief Set a fake image scale. */
void lv_image_set_scale(lv_obj_t *object, uint32_t scale);
/** @brief No-op image content alignment for layout-only host tests. */
static inline void lv_image_set_antialias(lv_obj_t *object, bool antialias)
{
    (void)object;
    (void)antialias;
}

static inline void lv_image_set_inner_align(lv_obj_t *object, int align)
{
    (void)object;
    (void)align;
}
/** @brief Return the index-th live fake child, or NULL. */
lv_obj_t *lv_obj_get_child(lv_obj_t *object, int32_t index);
/** @brief Return the number of live fake children. */
uint32_t lv_obj_get_child_count(const lv_obj_t *object);
/** @brief Delete a fake object. */
void lv_obj_delete(lv_obj_t *object);
/** @brief Drain deletion immediately in the single-threaded fake event loop. */
static inline void lv_obj_delete_async(lv_obj_t *object)
{
    lv_obj_delete(object);
}
/** @brief Register a fake object event callback and return its descriptor. */
void *lv_obj_add_event_cb(lv_obj_t *object, lv_event_cb_t callback,
                          lv_event_code_t code, void *user_data);
/** @brief Remove all fake callbacks matching one callback function. */
uint32_t lv_obj_remove_event_cb(lv_obj_t *object, lv_event_cb_t callback);
/** @brief Remove fake callbacks matching callback and user data. */
uint32_t lv_obj_remove_event_cb_with_user_data(lv_obj_t *object,
        lv_event_cb_t callback, void *user_data);
/** @brief Remove one fake callback descriptor. */
void *lv_obj_remove_event_dsc(lv_obj_t *object, void *descriptor);
/** @brief Return the fake object's parent. */
lv_obj_t *lv_obj_get_parent(const lv_obj_t *object);
/** @brief Move a fake child to an index (order is not modeled). */
void lv_obj_move_to_index(lv_obj_t *object, int32_t index);
/** @brief Report whether a fake object carries the clickable flag. */
bool lv_obj_is_clickable(const lv_obj_t *object);
/** @brief Return fake vertical scroll offset. */
int32_t lv_obj_get_scroll_y(const lv_obj_t *object);
/** @brief Return the fake object's y coordinate. */
int32_t lv_obj_get_y(const lv_obj_t *object);
/** @brief Return the fake object's height. */
int32_t lv_obj_get_height(const lv_obj_t *object);
/** @brief Set the fake object's position. */
void lv_obj_set_pos(lv_obj_t *object, int32_t x, int32_t y);
/** @brief Scroll a textarea into view (no-op in host tests). */
void lv_obj_scroll_to_view_recursive(lv_obj_t *object, int anim);
/** @brief Add a state bit to a fake object. */
void lv_obj_add_state(lv_obj_t *object, uint32_t state);
/** @brief Remove a state bit from a fake object. */
void lv_obj_remove_state(lv_obj_t *object, uint32_t state);
bool lv_obj_has_state(const lv_obj_t *object, uint32_t state);
bool lv_obj_is_valid(const lv_obj_t *object);
/** @brief Add a behavior flag to a fake object. */
void lv_obj_add_flag(lv_obj_t *object, uint32_t flag);
/** @brief Remove a behavior flag from a fake object. */
void lv_obj_remove_flag(lv_obj_t *object, uint32_t flag);
/* LVGL 9.6 dedicated per-flag setters (fake reuses the generic helpers). */
#define MT_FAKE_FLAG_SETTER(name, flag) \
    static inline void lv_obj_set_##name(lv_obj_t *object, bool en) \
    { \
        if (en) \
        { \
            lv_obj_add_flag(object, flag); \
        } \
        else \
        { \
            lv_obj_remove_flag(object, flag); \
        } \
    }
MT_FAKE_FLAG_SETTER(click_focusable, LV_OBJ_FLAG_CLICK_FOCUSABLE)
MT_FAKE_FLAG_SETTER(clickable, LV_OBJ_FLAG_CLICKABLE)
MT_FAKE_FLAG_SETTER(gesture_bubble, LV_OBJ_FLAG_GESTURE_BUBBLE)
MT_FAKE_FLAG_SETTER(hidden, LV_OBJ_FLAG_HIDDEN)
MT_FAKE_FLAG_SETTER(press_lock, LV_OBJ_FLAG_PRESS_LOCK)
MT_FAKE_FLAG_SETTER(scroll_elastic, LV_OBJ_FLAG_SCROLL_ELASTIC)
MT_FAKE_FLAG_SETTER(scroll_momentum, LV_OBJ_FLAG_SCROLL_MOMENTUM)
MT_FAKE_FLAG_SETTER(scrollable, LV_OBJ_FLAG_SCROLLABLE)
MT_FAKE_FLAG_SETTER(ignore_layout, LV_OBJ_FLAG_IGNORE_LAYOUT)
MT_FAKE_FLAG_SETTER(floating, LV_OBJ_FLAG_FLOATING)
#undef MT_FAKE_FLAG_SETTER
/** @brief Return a fake event code. */
lv_event_code_t lv_event_get_code(lv_event_t *event);

static inline void lv_event_stop_processing(lv_event_t *event)
{
    (void)event;
}
/** @brief Return fake callback user data. */
void *lv_event_get_user_data(lv_event_t *event);
/** @brief Return the event target (the same object; no bubbling). */
lv_obj_t *lv_event_get_target(lv_event_t *event);
/** @brief Return the event's current target (the same object). */
lv_obj_t *lv_event_get_current_target(lv_event_t *event);
/** @brief Dispatch an event to an object's stored callback (if matching). */
lv_result_t lv_obj_send_event(lv_obj_t *object, lv_event_code_t code,
                              void *param);
/** @brief No-op deferred callback post for layout-only host tests. */
static inline lv_result_t lv_async_call(void (*callback)(void *),
                                        void *user_data)
{
    (void)callback;
    (void)user_data;
    return LV_RESULT_OK;
}
/** @brief Resolve an object's layout (no-op in layout-only host tests). */
void lv_obj_update_layout(lv_obj_t *object);
/** @brief Content width of a fake object, in pixels. */
int32_t lv_obj_get_content_width(const lv_obj_t *object);
/** @brief Return the fake object's text font. */
const lv_font_t *lv_obj_get_style_text_font(const lv_obj_t *object,
        int selector);
/** @brief Return the fake object's text letter spacing. */
int32_t lv_obj_get_style_text_letter_space(const lv_obj_t *object,
        int selector);
/** @brief Attach caller data to a fake object. */
void lv_obj_set_user_data(lv_obj_t *object, void *user_data);
/** @brief Set a fake per-object user flag (layout tests do not use flags). */
#ifdef APPS_HOST_TRACK_USER_FLAGS
void lv_obj_set_user_flag(lv_obj_t *object, uint32_t bit, bool value);
bool lv_obj_get_user_flag(const lv_obj_t *object, uint32_t bit);
#else
static inline void lv_obj_set_user_flag(lv_obj_t *object, uint32_t bit,
                                        bool value)
{
    (void)object;
    (void)bit;
    (void)value;
}
static inline bool lv_obj_get_user_flag(const lv_obj_t *object, uint32_t bit)
{
    (void)object;
    (void)bit;
    return false;
}
#endif
/** @brief Return the caller data attached to a fake object. */
void *lv_obj_get_user_data(lv_obj_t *object);
/** @brief Delete every fake child of an object. */
void lv_obj_clean(lv_obj_t *object);
/** @brief Set fake label text. */
void lv_label_set_text(lv_obj_t *label, const char *text);
/** @brief Return fake label text. */
const char *lv_label_get_text(const lv_obj_t *label);
/** @brief Record an explicitly assigned fake text font. */
void lv_obj_set_style_text_font(lv_obj_t *object, const lv_font_t *font,
                                int selector);
/** @brief Record a fake translate_y style. */
void lv_obj_set_style_translate_y(lv_obj_t *object, int32_t value, int selector);
/** @brief Record a fake object opacity style. */
void lv_obj_set_style_opa(lv_obj_t *object, int value, int selector);

/**
 * @brief Generate no-op LVGL compatibility functions for layout-only tests.
 * @note Generated names intentionally mirror the external LVGL API.
 */
#define APPS_HOST_LV_NOOP_2(name, type1, type2) \
    static inline void name(type1 first, type2 second) \
    { \
        (void)first; \
        (void)second; \
    }

#define APPS_HOST_LV_NOOP_3(name, type1, type2, type3) \
    static inline void name(type1 first, type2 second, type3 third) \
    { \
        (void)first; \
        (void)second; \
        (void)third; \
    }

#define APPS_HOST_LV_NOOP_4(name, type1, type2, type3, type4) \
    static inline void name(type1 first, type2 second, type3 third, type4 fourth) \
    { \
        (void)first; \
        (void)second; \
        (void)third; \
        (void)fourth; \
    }

#define LV_SCALE_MODE_ROUND_INNER 1
static inline lv_obj_t *lv_scale_create(lv_obj_t *parent)
{
    return lv_obj_create(parent);
}

APPS_HOST_LV_NOOP_2(lv_scale_set_mode, lv_obj_t *, int)
APPS_HOST_LV_NOOP_2(lv_scale_set_angle_range, lv_obj_t *, uint32_t)
APPS_HOST_LV_NOOP_2(lv_scale_set_rotation, lv_obj_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_scale_set_total_tick_count, lv_obj_t *, uint32_t)
APPS_HOST_LV_NOOP_2(lv_scale_set_major_tick_every, lv_obj_t *, uint32_t)
APPS_HOST_LV_NOOP_2(lv_scale_set_label_show, lv_obj_t *, bool)

#define LV_ANIM_OFF 0
APPS_HOST_LV_NOOP_3(lv_bar_set_range, lv_obj_t *, int32_t, int32_t)
APPS_HOST_LV_NOOP_3(lv_bar_set_value, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_slider_set_range, lv_obj_t *, int32_t, int32_t)
APPS_HOST_LV_NOOP_3(lv_slider_set_value, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_2(lv_roller_set_visible_row_count, lv_obj_t *, int)
APPS_HOST_LV_NOOP_2(lv_obj_set_flex_flow, lv_obj_t *, int)
APPS_HOST_LV_NOOP_2(lv_obj_set_flex_grow, lv_obj_t *, int)
APPS_HOST_LV_NOOP_2(lv_obj_set_ext_click_area, lv_obj_t *, int32_t)
#ifdef APPS_HOST_TRACK_OBJECT_PROPS
    void lv_obj_set_height(lv_obj_t *object, int32_t height);
#else
    APPS_HOST_LV_NOOP_2(lv_obj_set_height, lv_obj_t *, int32_t)
#endif
APPS_HOST_LV_NOOP_2(lv_obj_set_scroll_dir, lv_obj_t *, int)
APPS_HOST_LV_NOOP_2(lv_obj_set_scrollbar_mode, lv_obj_t *, int)
#ifdef MENU_APP_TESTING
    /** @brief Return the screen or tile width used by the menu test. */
    int32_t lv_obj_get_width(const lv_obj_t *object);
    /** @brief Record the width assigned to a menu tile. */
    void lv_obj_set_width(lv_obj_t *object, int32_t width);
#else
    APPS_HOST_LV_NOOP_2(lv_obj_set_width, lv_obj_t *, int32_t)
#endif
APPS_HOST_LV_NOOP_2(lv_label_set_long_mode, lv_obj_t *, int)
APPS_HOST_LV_NOOP_2(lv_textarea_set_password_bullet, lv_obj_t *, const char *)
APPS_HOST_LV_NOOP_3(lv_obj_set_size, lv_obj_t *, int32_t, int32_t)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_bg_color, lv_obj_t *, lv_color_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_bg_opa, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_arc_color, lv_obj_t *, lv_color_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_arc_opa, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_arc_width, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_width, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_all, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_bottom, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_column, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_text_letter_space, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_gap, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_left, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_right, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_row, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_top, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_ver, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_pad_hor, lv_obj_t *, int32_t, int)

/** @brief Host fixtures report zero padding before safe-area adjustment. */
static inline int32_t lv_obj_get_style_pad_left(const lv_obj_t *object, int selector)
{
    (void)object;
    (void)selector;
    return 0;
}

static inline int32_t lv_obj_get_style_pad_right(const lv_obj_t *object, int selector)
{
    (void)object;
    (void)selector;
    return 0;
}

static inline int32_t lv_obj_get_style_pad_top(const lv_obj_t *object, int selector)
{
    (void)object;
    (void)selector;
    return 0;
}

static inline int32_t lv_obj_get_style_pad_bottom(const lv_obj_t *object, int selector)
{
    (void)object;
    (void)selector;
    return 0;
}
APPS_HOST_LV_NOOP_3(lv_obj_set_style_radius, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_shadow_width, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_shadow_opa, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_outline_width, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_outline_opa, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_border_width, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_border_color, lv_obj_t *, lv_color_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_border_opa, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_border_side, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_clip_corner, lv_obj_t *, bool, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_text_align, lv_obj_t *, int, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_text_color, lv_obj_t *, lv_color_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_text_opa, lv_obj_t *, int, int)
#ifdef APPS_HOST_RECORD_IMAGE_RECOLOR
void lv_obj_set_style_image_recolor(lv_obj_t *object, lv_color_t color,
                                    int selector);
void lv_obj_set_style_image_recolor_opa(lv_obj_t *object, int opacity,
                                        int selector);
#else
APPS_HOST_LV_NOOP_3(lv_obj_set_style_image_recolor, lv_obj_t *, lv_color_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_image_recolor_opa, lv_obj_t *, int, int)
#endif
APPS_HOST_LV_NOOP_3(lv_obj_set_style_text_line_space, lv_obj_t *, int32_t, int)
#ifdef APPS_HOST_TRACK_OBJECT_PROPS
void lv_obj_set_style_min_height(lv_obj_t *object, int32_t height,
                                 int selector);
#else
APPS_HOST_LV_NOOP_3(lv_obj_set_style_min_height, lv_obj_t *, int32_t, int)
#endif
APPS_HOST_LV_NOOP_3(lv_obj_set_style_arc_rounded, lv_obj_t *, bool, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_max_height, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_set_style_max_width, lv_obj_t *, int32_t, int)
APPS_HOST_LV_NOOP_3(lv_obj_add_style, lv_obj_t *, const lv_style_t *, int)
APPS_HOST_LV_NOOP_4(lv_obj_align, lv_obj_t *, int, int32_t, int32_t)
#ifdef APPS_HOST_TRACK_OBJECT_PROPS
void lv_obj_set_flex_align(lv_obj_t *object, int main_place,
                           int cross_place, int track_place);
#else
APPS_HOST_LV_NOOP_4(lv_obj_set_flex_align, lv_obj_t *, int, int, int)
#endif

/** @brief Initialize a fake static style. */
static inline void lv_style_init(lv_style_t *style)
{
    (void)style;
}
APPS_HOST_LV_NOOP_2(lv_style_set_bg_color, lv_style_t *, lv_color_t)
APPS_HOST_LV_NOOP_2(lv_style_set_bg_opa, lv_style_t *, int)
APPS_HOST_LV_NOOP_2(lv_style_set_border_side, lv_style_t *, int)
APPS_HOST_LV_NOOP_2(lv_style_set_border_color, lv_style_t *, lv_color_t)
APPS_HOST_LV_NOOP_2(lv_style_set_border_opa, lv_style_t *, int)
APPS_HOST_LV_NOOP_2(lv_style_set_border_width, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_all, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_bottom, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_column, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_gap, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_left, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_right, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_row, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_pad_top, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_radius, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_shadow_width, lv_style_t *, int32_t)
APPS_HOST_LV_NOOP_2(lv_style_set_text_align, lv_style_t *, int)
APPS_HOST_LV_NOOP_2(lv_style_set_text_color, lv_style_t *, lv_color_t)
APPS_HOST_LV_NOOP_2(lv_style_set_text_font, lv_style_t *, const lv_font_t *)
APPS_HOST_LV_NOOP_2(lv_style_set_text_line_space, lv_style_t *, int32_t)

/** @brief Convert a host RGB value to the fake LVGL color type. */
static inline lv_color_t lv_color_hex(uint32_t color)
{
    return color;
}

/** @brief Remove fake object styles. */
static inline void lv_obj_remove_style_all(lv_obj_t *object)
{
    (void)object;
}

/** @brief Center a fake object. */
static inline void lv_obj_center(lv_obj_t *object)
{
    (void)object;
}

/** @brief Opaque fake LVGL timer. */
typedef struct lv_timer_t
{
    void (*callback)(struct lv_timer_t *timer);
    void *user_data;
    uint32_t period_ms;
    bool paused;
} lv_timer_t;

/** @brief Create a fake timer; the caller steps it explicitly. */
lv_timer_t *lv_timer_create(void (*callback)(lv_timer_t *timer),
                            uint32_t period_ms, void *user_data);
/** @brief Delete a fake timer. */
void lv_timer_delete(lv_timer_t *timer);
/** @brief Pause a fake timer. */
void lv_timer_pause(lv_timer_t *timer);
/** @brief Resume a fake timer. */
void lv_timer_resume(lv_timer_t *timer);
/** @brief Run one fake timer period. */
void lv_timer_step(lv_timer_t *timer);
/** @brief Return a fake timer's user data. */
void *lv_timer_get_user_data(lv_timer_t *timer);
/** @brief Delete every fake timer a test created and forgot. */
void lv_timer_reset_all(void);

/** @brief Input device and point used by pull-refresh tests. */
typedef struct lv_indev_t lv_indev_t;
typedef struct lv_point_t
{
    int32_t x;
    int32_t y;
} lv_point_t;
/** @brief Return the input device attached to an event. */
lv_indev_t *lv_event_get_indev(lv_event_t *event);
/** @brief Read the last fake pointer position. */
void lv_indev_get_point(const lv_indev_t *indev, lv_point_t *point);
/** @brief Consume the release of a fake input device. */
void lv_indev_wait_release(lv_indev_t *indev);

/** @brief Minimal animation record for toast/pull-refresh tests. */
typedef struct lv_anim_t
{
    void *var;
    int32_t start_value;
    int32_t end_value;
    int32_t current_value;
    uint32_t duration;
    void (*exec_cb)(void *object, int32_t value);
    int32_t (*path_cb)(const struct lv_anim_t *animation);
    void (*completed_cb)(struct lv_anim_t *animation);
} lv_anim_t;
/** @brief Initialize an animation record. */
void lv_anim_init(lv_anim_t *animation);
/** @brief Set the animation target variable. */
void lv_anim_set_var(lv_anim_t *animation, void *var);
/** @brief Set animation start/end values. */
void lv_anim_set_values(lv_anim_t *animation, int32_t start, int32_t end);
/** @brief Set animation duration. */
void lv_anim_set_duration(lv_anim_t *animation, uint32_t duration);
/** @brief Set animation exec callback. */
void lv_anim_set_exec_cb(lv_anim_t *animation,
                         void (*exec_cb)(void *object, int32_t value));
/** @brief Set animation path callback. */
void lv_anim_set_path_cb(lv_anim_t *animation,
                         int32_t (*path_cb)(const lv_anim_t *animation));
/** @brief Set animation completion callback. */
void lv_anim_set_completed_cb(lv_anim_t *animation,
                              void (*completed_cb)(lv_anim_t *animation));
/** @brief Start a fake animation. */
void *lv_anim_start(const lv_anim_t *animation);
/** @brief Delete fake animations matching var and callback. */
bool lv_anim_delete(void *var, void (*exec_cb)(void *object, int32_t value));
/** @brief Fake easing path callbacks. */
int32_t lv_anim_path_ease_in(const lv_anim_t *animation);
int32_t lv_anim_path_ease_out(const lv_anim_t *animation);

#undef APPS_HOST_LV_NOOP_2
#undef APPS_HOST_LV_NOOP_3
#undef APPS_HOST_LV_NOOP_4

#endif /* __APPS_HOST_LVGL_H__ */
