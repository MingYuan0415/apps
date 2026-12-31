#define DBG_TAG "calculator_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_ui.h"
#include "calculator_math.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CALCULATOR_COLOR_ROOT        0x111820
#define CALCULATOR_COLOR_DISPLAY     0x1A242C
#define CALCULATOR_COLOR_INK         0x122A2B
#define CALCULATOR_COLOR_TEXT        0xF2F8F6
#define CALCULATOR_COLOR_MUTED       0xA9C8C2
#define CALCULATOR_COLOR_MINT        0xC8EAD6
#define CALCULATOR_COLOR_DIGIT       0x222E36
#define CALCULATOR_COLOR_DIGIT_HI    0x2C3A43
#define CALCULATOR_COLOR_FUNCTION    0x304046
#define CALCULATOR_COLOR_FUNCTION_HI 0x3B4F55
#define CALCULATOR_COLOR_OPERATOR    0x15534E
#define CALCULATOR_COLOR_OPERATOR_HI 0x1F6760
#define CALCULATOR_COLOR_EQUALS      0xBFE8D0
#define CALCULATOR_COLOR_EQUALS_HI   0xCFEFDD
#define CALCULATOR_COLOR_WARNING     0xFF9E9E

#define CALCULATOR_DISPLAY_HEIGHT 128
#define CALCULATOR_KEY_RADIUS     11
#define CALCULATOR_KEY_GAP        6

static lv_style_t s_key_base;
static lv_style_t s_key_digit;
static lv_style_t s_key_digit_pressed;
static lv_style_t s_key_function;
static lv_style_t s_key_function_pressed;
static lv_style_t s_key_operator;
static lv_style_t s_key_operator_pressed;
static lv_style_t s_key_equals;
static lv_style_t s_key_equals_pressed;
static lv_style_t s_keypad;
static lv_style_t s_key_row;
static lv_style_t s_label_right;
static bool s_styles_ready;

static void _calculator_styles_init(void)
{
    if (s_styles_ready)
    {
        return;
    }
    lv_style_init(&s_key_base);
    lv_style_set_radius(&s_key_base, CALCULATOR_KEY_RADIUS);
    lv_style_set_shadow_width(&s_key_base, 0);
    lv_style_set_pad_all(&s_key_base, 0);
    lv_style_set_border_width(&s_key_base, 0);
    lv_style_set_bg_opa(&s_key_base, LV_OPA_COVER);

    lv_style_init(&s_key_digit);
    lv_style_set_bg_color(&s_key_digit,
                          lv_color_hex(CALCULATOR_COLOR_DIGIT));
    lv_style_init(&s_key_digit_pressed);
    lv_style_set_bg_color(&s_key_digit_pressed,
                          lv_color_hex(CALCULATOR_COLOR_DIGIT_HI));

    lv_style_init(&s_key_function);
    lv_style_set_bg_color(&s_key_function,
                          lv_color_hex(CALCULATOR_COLOR_FUNCTION));
    lv_style_init(&s_key_function_pressed);
    lv_style_set_bg_color(&s_key_function_pressed,
                          lv_color_hex(CALCULATOR_COLOR_FUNCTION_HI));

    lv_style_init(&s_key_operator);
    lv_style_set_bg_color(&s_key_operator,
                          lv_color_hex(CALCULATOR_COLOR_OPERATOR));
    lv_style_init(&s_key_operator_pressed);
    lv_style_set_bg_color(&s_key_operator_pressed,
                          lv_color_hex(CALCULATOR_COLOR_OPERATOR_HI));

    lv_style_init(&s_key_equals);
    lv_style_set_bg_color(&s_key_equals,
                          lv_color_hex(CALCULATOR_COLOR_EQUALS));
    lv_style_init(&s_key_equals_pressed);
    lv_style_set_bg_color(&s_key_equals_pressed,
                          lv_color_hex(CALCULATOR_COLOR_EQUALS_HI));

    lv_style_init(&s_keypad);
    lv_style_set_pad_row(&s_keypad, CALCULATOR_KEY_GAP);
    lv_style_set_pad_left(&s_keypad, 12);
    lv_style_set_pad_right(&s_keypad, 12);
    lv_style_set_pad_top(&s_keypad, 8);
    lv_style_set_pad_bottom(&s_keypad, 12);

    lv_style_init(&s_key_row);
    lv_style_set_pad_column(&s_key_row, CALCULATOR_KEY_GAP);

    lv_style_init(&s_label_right);
    lv_style_set_text_align(&s_label_right, LV_TEXT_ALIGN_RIGHT);

    s_styles_ready = true;
}

/** @brief Action one keypad button performs on the engine. */
typedef enum
{
    CALCULATOR_KEY_DIGIT = 0,  /**< Append @c digit to the entry. */
    CALCULATOR_KEY_DECIMAL,    /**< Start or extend a fractional entry. */
    CALCULATOR_KEY_SIGN,       /**< Toggle the entry sign. */
    CALCULATOR_KEY_PERCENT,    /**< Divide the entry by one hundred. */
    CALCULATOR_KEY_BACKSPACE,  /**< Delete the last entry character. */
    CALCULATOR_KEY_CLEAR,      /**< Reset the whole calculation. */
    CALCULATOR_KEY_OPERATOR,   /**< Arm the binary operation @c op. */
    CALCULATOR_KEY_EQUALS,     /**< Finish the pending operation. */
} calculator_key_kind_t;

/** @brief One immutable keypad button: caption, action and colour role. */
typedef struct calculator_key
{
    const char *caption;         /**< Key text or LVGL symbol. */
    calculator_key_kind_t kind;  /**< Engine action performed on click. */
    calculator_math_op_t op;     /**< Operation armed by an OPERATOR key. */
    char digit;                  /**< Digit appended by a DIGIT key. */
    bool symbol;                 /**< Caption needs the built-in symbol font. */
    bool ring;                   /**< Key is the accent-filled primary action. */
} calculator_key_t;

typedef struct calculator_page_state
{
    lv_obj_t *root;
    calculator_math_t math;
    lv_obj_t *expression_label;
    lv_obj_t *value_label;
} calculator_page_state_t;

_Static_assert(sizeof(calculator_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Calculator page state exceeds lifecycle arena slot");

/* Keys read left to right, four per row, five rows: functions and the pending
 * operand stay above the digits and the primary action sits bottom right. */
#define CALCULATOR_KEY_COLUMNS 4

static const calculator_key_t s_keys[] =
{
    {
        .caption = "C", .kind = CALCULATOR_KEY_CLEAR,
    },
    {
        .caption = LV_SYMBOL_BACKSPACE, .kind = CALCULATOR_KEY_BACKSPACE,
        .symbol = true,
    },
    {
        .caption = "%", .kind = CALCULATOR_KEY_PERCENT,
    },
    {
        .caption = "÷", .kind = CALCULATOR_KEY_OPERATOR,
        .op = CALCULATOR_MATH_OP_DIVIDE,
    },
    {
        .caption = "7", .kind = CALCULATOR_KEY_DIGIT, .digit = '7',
    },
    {
        .caption = "8", .kind = CALCULATOR_KEY_DIGIT, .digit = '8',
    },
    {
        .caption = "9", .kind = CALCULATOR_KEY_DIGIT, .digit = '9',
    },
    {
        .caption = "×", .kind = CALCULATOR_KEY_OPERATOR,
        .op = CALCULATOR_MATH_OP_MULTIPLY,
    },
    {
        .caption = "4", .kind = CALCULATOR_KEY_DIGIT, .digit = '4',
    },
    {
        .caption = "5", .kind = CALCULATOR_KEY_DIGIT, .digit = '5',
    },
    {
        .caption = "6", .kind = CALCULATOR_KEY_DIGIT, .digit = '6',
    },
    {
        .caption = "-", .kind = CALCULATOR_KEY_OPERATOR,
        .op = CALCULATOR_MATH_OP_SUBTRACT,
    },
    {
        .caption = "1", .kind = CALCULATOR_KEY_DIGIT, .digit = '1',
    },
    {
        .caption = "2", .kind = CALCULATOR_KEY_DIGIT, .digit = '2',
    },
    {
        .caption = "3", .kind = CALCULATOR_KEY_DIGIT, .digit = '3',
    },
    {
        .caption = "+", .kind = CALCULATOR_KEY_OPERATOR,
        .op = CALCULATOR_MATH_OP_ADD,
    },
    {
        .caption = "±", .kind = CALCULATOR_KEY_SIGN,
    },
    {
        .caption = "0", .kind = CALCULATOR_KEY_DIGIT, .digit = '0',
    },
    {
        .caption = ".", .kind = CALCULATOR_KEY_DECIMAL,
    },
    {
        .caption = "=", .kind = CALCULATOR_KEY_EQUALS,
        .ring = true,
    },
};

#define CALCULATOR_KEY_COUNT (sizeof(s_keys) / sizeof(s_keys[0]))

_Static_assert(CALCULATOR_KEY_COUNT % CALCULATOR_KEY_COLUMNS == 0U,
               "Calculator keypad must hold whole rows");

/* Keep ordinary values at their natural spacing. A long expression can use
 * slightly tighter figures before needing a horizontal scroll. */
static void _calculator_display_text(lv_obj_t *label, const char *text)
{
    const int32_t width = lv_obj_get_width(label);
    lv_point_t size;
    const lv_font_t *font = lv_obj_get_style_text_font(label, 0);
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t spacing = 0;
    if (width > 0 && size.x > width)
    {
        lv_text_get_size(&size, text, font, -1, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        spacing = size.x > width ? -2 : -1;
    }
    lv_obj_set_style_text_letter_space(label, spacing, 0);
    app_ui_label_set_text_if(label, text);
}

static void _calculator_value_font(lv_obj_t *label, const char *text)
{
    const lv_font_t *huge = app_ui_font(APP_THEME_FONT_HUGE);
    const lv_font_t *big = app_ui_font(APP_THEME_FONT_BIGL);
    const int32_t width = lv_obj_get_width(label);
    lv_point_t size;
    lv_text_get_size(&size, text, huge, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const bool long_value = width > 0 && size.x > width;
    lv_obj_set_style_text_font(label, long_value ? big : huge, 0);
}

static void _calculator_render(calculator_page_state_t *state)
{
    const uint32_t color = calculator_math_is_error(&state->math) ?
                           CALCULATOR_COLOR_WARNING : CALCULATOR_COLOR_TEXT;
    if (state->value_label != NULL)
    {
        const char *value = calculator_math_display(&state->math);
        lv_obj_set_style_text_color(state->value_label, lv_color_hex(color), 0);
        _calculator_value_font(state->value_label, value);
        _calculator_display_text(state->value_label, value);
    }
    if (state->expression_label != NULL)
    {
        _calculator_display_text(state->expression_label,
                                 calculator_math_expression(&state->math));
    }
}

static void _calculator_key_event(lv_event_t *event)
{
    calculator_page_state_t *state = lv_event_get_user_data(event);
    lv_obj_t *key = lv_event_get_target(event);
    if (state == NULL || key == NULL)
    {
        return;
    }
    const size_t index = (size_t)(uintptr_t)lv_obj_get_user_data(key);
    if (index >= CALCULATOR_KEY_COUNT)
    {
        return;
    }

    const calculator_key_t *descriptor = &s_keys[index];
    switch (descriptor->kind)
    {
    case CALCULATOR_KEY_DIGIT:
        calculator_math_digit(&state->math, descriptor->digit);
        break;
    case CALCULATOR_KEY_DECIMAL:
        calculator_math_decimal(&state->math);
        break;
    case CALCULATOR_KEY_SIGN:
        calculator_math_sign(&state->math);
        break;
    case CALCULATOR_KEY_PERCENT:
        calculator_math_percent(&state->math);
        break;
    case CALCULATOR_KEY_BACKSPACE:
        calculator_math_backspace(&state->math);
        break;
    case CALCULATOR_KEY_CLEAR:
        calculator_math_clear(&state->math);
        break;
    case CALCULATOR_KEY_OPERATOR:
        calculator_math_operator(&state->math, descriptor->op);
        break;
    case CALCULATOR_KEY_EQUALS:
        calculator_math_equals(&state->math);
        break;
    default:
        return;
    }
    _calculator_render(state);
}

static lv_obj_t *_calculator_make_key(lv_obj_t *row,
                                      const calculator_key_t *descriptor,
                                      size_t index, void *user_data)
{
    lv_obj_t *key = lv_button_create(row);
    if (key == NULL)
    {
        return NULL;
    }
    lv_obj_remove_style_all(key);
    app_ui_click_only(key);
    lv_obj_set_width(key, 0);
    lv_obj_set_flex_grow(key, 1);
    lv_obj_set_height(key, LV_PCT(100));
    lv_obj_add_style(key, &s_key_base, 0);
    if (descriptor->ring)
    {
        lv_obj_add_style(key, &s_key_equals, 0);
        lv_obj_add_style(key, &s_key_equals_pressed, LV_STATE_PRESSED);
    }
    else if (descriptor->kind == CALCULATOR_KEY_OPERATOR)
    {
        lv_obj_add_style(key, &s_key_operator, 0);
        lv_obj_add_style(key, &s_key_operator_pressed, LV_STATE_PRESSED);
    }
    else if (descriptor->kind != CALCULATOR_KEY_DIGIT &&
             descriptor->kind != CALCULATOR_KEY_DECIMAL)
    {
        lv_obj_add_style(key, &s_key_function, 0);
        lv_obj_add_style(key, &s_key_function_pressed, LV_STATE_PRESSED);
    }
    else
    {
        lv_obj_add_style(key, &s_key_digit, 0);
        lv_obj_add_style(key, &s_key_digit_pressed, LV_STATE_PRESSED);
    }
    lv_obj_set_user_data(key, (void *)(uintptr_t)index);
    lv_obj_add_event_cb(key, _calculator_key_event, LV_EVENT_CLICKED,
                        user_data);

    lv_obj_t *caption = lv_label_create(key);
    if (caption != NULL)
    {
        /* LVGL symbol glyphs only exist in the built-in default font. */
        lv_obj_set_style_text_font(caption, descriptor->symbol ? LV_FONT_DEFAULT :
                                   app_ui_font(APP_THEME_FONT_HEAD), 0);
        lv_obj_set_style_text_color(caption, lv_color_hex(
                                        descriptor->ring ? CALCULATOR_COLOR_INK :
                                        descriptor->kind == CALCULATOR_KEY_OPERATOR ?
                                        CALCULATOR_COLOR_MINT : CALCULATOR_COLOR_TEXT), 0);
        lv_label_set_text(caption, descriptor->caption);
        lv_obj_center(caption);
    }
    return key;
}

static void _calculator_build_display(calculator_page_state_t *state)
{
    lv_obj_t *display = lv_obj_create(state->root);
    if (display == NULL)
    {
        return;
    }
    lv_obj_remove_style_all(display);
    lv_obj_set_width(display, LV_PCT(100));
    lv_obj_set_height(display, CALCULATOR_DISPLAY_HEIGHT);
    lv_obj_set_style_bg_color(display, lv_color_hex(CALCULATOR_COLOR_DISPLAY), 0);
    lv_obj_set_style_bg_opa(display, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_left(display, 12, 0);
    lv_obj_set_style_pad_right(display, 12, 0);
    lv_obj_set_style_pad_top(display, 4, 0);
    /* Give the result the full 72 px below the header. Bottom padding
     * would start vertical scrolling for fonts with a line taller than 64 px. */
    lv_obj_set_flex_flow(display, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(display, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    app_ui_make_passive(display, false);

    lv_obj_t *header = lv_obj_create(display);
    if (header != NULL)
    {
        lv_obj_remove_style_all(header);
        lv_obj_set_width(header, LV_PCT(100));
        lv_obj_set_height(header, 52);
        lv_obj_set_style_pad_column(header, 4, 0);
        lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        app_ui_make_passive(header, false);

        /* Back is the 52 px leading child; the flex row reclaims its width
         * when common hides it instead of reserving space. */
        (void)app_ui_back_create(header, CALCULATOR_COLOR_TEXT);

        state->expression_label = lv_label_create(header);
        if (state->expression_label != NULL)
        {
            lv_obj_set_width(state->expression_label, 0);
            lv_obj_set_flex_grow(state->expression_label, 1);
            lv_label_set_long_mode(state->expression_label,
                                   LV_LABEL_LONG_SCROLL);
            lv_obj_add_style(state->expression_label, &s_label_right, 0);
            lv_obj_set_style_text_font(state->expression_label,
                                       app_ui_font(APP_THEME_FONT_SMALL), 0);
            lv_obj_set_style_text_color(state->expression_label,
                                        lv_color_hex(CALCULATOR_COLOR_MUTED), 0);
            lv_label_set_text(state->expression_label, "");
        }
    }

    state->value_label = lv_label_create(display);
    if (state->value_label != NULL)
    {
        lv_obj_set_width(state->value_label, LV_PCT(100));
        lv_obj_set_height(state->value_label, 0);
        lv_obj_set_flex_grow(state->value_label, 1);
        lv_label_set_long_mode(state->value_label, LV_LABEL_LONG_SCROLL);
        lv_obj_add_style(state->value_label, &s_label_right, 0);
        lv_obj_set_style_text_font(state->value_label,
                                   app_ui_font(APP_THEME_FONT_HUGE), 0);
        lv_obj_set_style_text_color(state->value_label,
                                    lv_color_hex(CALCULATOR_COLOR_TEXT), 0);
        lv_label_set_text(state->value_label,
                          calculator_math_display(&state->math));
    }
}

static void _calculator_build_keypad(calculator_page_state_t *state)
{
    lv_obj_t *keypad = lv_obj_create(state->root);
    lv_obj_remove_style_all(keypad);
    lv_obj_set_width(keypad, LV_PCT(100));
    lv_obj_set_height(keypad, 0);
    lv_obj_set_flex_grow(keypad, 1);
    lv_obj_set_flex_flow(keypad, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(keypad, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_add_style(keypad, &s_keypad, 0);
    app_ui_make_passive(keypad, false);

    const size_t rows = CALCULATOR_KEY_COUNT / CALCULATOR_KEY_COLUMNS;
    for (size_t row = 0U; row < rows; row++)
    {
        lv_obj_t *line = lv_obj_create(keypad);
        if (line == NULL)
        {
            return;
        }
        lv_obj_remove_style_all(line);
        lv_obj_set_width(line, LV_PCT(100));
        lv_obj_set_height(line, 0);
        lv_obj_set_flex_grow(line, 1);
        lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_add_style(line, &s_key_row, 0);
        app_ui_make_passive(line, false);

        for (size_t column = 0U; column < CALCULATOR_KEY_COLUMNS; column++)
        {
            const size_t index = row * CALCULATOR_KEY_COLUMNS + column;
            (void)_calculator_make_key(line, &s_keys[index], index, state);
        }
    }
}

static void _calculator_start(const app_manager_page_context_t *context)
{
    calculator_page_state_t *state = context->state;
    calculator_math_init(&state->math);
}

static void _calculator_mount(const app_manager_page_context_t *context)
{
    calculator_page_state_t *state = context->state;
    _calculator_styles_init();
    lv_obj_t *root = app_ui_root_create(context->screen,
                                        CALCULATOR_COLOR_ROOT);
    if (root == NULL)
    {
        return;
    }
    state->root = root;
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    app_ui_apply_safe_padding(root, true, true, true);
    _calculator_build_display(state);
    _calculator_build_keypad(state);
    lv_obj_update_layout(state->root);
    _calculator_render(state);
}

static void _calculator_unmount(const app_manager_page_context_t *context)
{
    calculator_page_state_t *state = context->state;
    lv_obj_delete(state->root);
    state->root = NULL;
    state->expression_label = NULL;
    state->value_label = NULL;
}

static const app_manager_page_ops_t s_calculator_ops =
{
    .start = _calculator_start,
    .mount = _calculator_mount,
    .unmount = _calculator_unmount,
};

static const app_manager_page_definition_t s_calculator_definition =
{
    .ops = &s_calculator_ops,
    .memory_size = sizeof(calculator_page_state_t),
};

static const app_manager_page_route_t s_calculator_routes[] =
{
    {
        .page_id = "root", .definition = &s_calculator_definition,
        .user_data = NULL
    },
};

APP_MANAGER_APP_EXPORT_META(calculator, APP_IMAGE_CALCULATOR_ICON, "计算器",
                            APP_MANAGER_ID_CALCULATOR, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_calculator_routes, 15U,
                            "四则运算");
