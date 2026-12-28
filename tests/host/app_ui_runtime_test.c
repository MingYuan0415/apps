#include "app_ui.h"
#include "app_ui_ime.h"
#include "app_manager_ids.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAKE_OBJECT_CAPACITY 768U
#define FAKE_CALLBACK_CAPACITY 8U
#define FAKE_TEXT_BYTES 128U
#define FAKE_TEXTAREA_BYTES 2200U
#define FAKE_TIMER_CAPACITY 16U
#define FAKE_ANIM_CAPACITY 16U

typedef struct fake_callback
{
    bool used;
    lv_event_cb_t callback;
    lv_event_code_t code;
    void *user_data;
} fake_callback_t;

typedef struct fake_timer
{
    lv_timer_t base;
    bool live;
} fake_timer_t;

struct lv_obj_t
{
    bool live;
    bool label;
    bool textarea;
    bool keyboard;
    lv_obj_t *parent;
    uint32_t flags;
    uint32_t state;
    uint32_t user_flags;
    void *user_data;
    char text[FAKE_TEXT_BYTES];
    char textarea_text[FAKE_TEXTAREA_BYTES];
    uint32_t cursor_pos;
    uint32_t max_length;
    bool one_line;
    uint32_t selected_button;
    const char *const *map;
    lv_obj_t *keyboard_target;
    fake_callback_t callbacks[FAKE_CALLBACK_CAPACITY];
    int32_t height;
    int32_t y;
    int32_t translate_y;
    int32_t opacity;
    const lv_font_t *font;
    const lv_image_dsc_t *image_src;
    uint32_t image_scale_calls;
};

struct lv_event_t
{
    lv_event_code_t code;
    lv_obj_t *target;
    lv_obj_t *current_target;
    void *user_data;
    lv_indev_t *indev;
    bool stopped;
};

struct lv_indev_t
{
    int32_t unused;
};

static lv_obj_t s_screen;
static lv_obj_t s_objects[FAKE_OBJECT_CAPACITY];
static fake_timer_t s_timers[FAKE_TIMER_CAPACITY];
static lv_anim_t s_anims[FAKE_ANIM_CAPACITY];
static bool s_anim_live[FAKE_ANIM_CAPACITY];
static lv_indev_t s_indev;
static const lv_font_t s_font = { 1 };
static lv_event_code_t s_last_sent_event;
static size_t s_timer_next;

static void _fake_reset(void)
{
    memset(s_objects, 0, sizeof(s_objects));
    memset(s_timers, 0, sizeof(s_timers));
    s_timer_next = 0U;
    memset(s_anims, 0, sizeof(s_anims));
    memset(s_anim_live, 0, sizeof(s_anim_live));
    memset(&s_screen, 0, sizeof(s_screen));
    s_screen.live = true;
    s_last_sent_event = -1;
}

static lv_obj_t *_fake_object_create(lv_obj_t *parent, bool label,
                                     bool textarea, bool keyboard)
{
    for (size_t index = 0U; index < FAKE_OBJECT_CAPACITY; ++index)
    {
        if (!s_objects[index].live)
        {
            s_objects[index] = (lv_obj_t)
            {
                .live = true,
                .label = label,
                .textarea = textarea,
                .keyboard = keyboard,
                .parent = parent,
                .flags = label ? 0U : LV_OBJ_FLAG_CLICKABLE,
            };
            return &s_objects[index];
        }
    }
    assert(false);
    return NULL;
}

static bool _fake_is_descendant(const lv_obj_t *object, const lv_obj_t *root)
{
    for (const lv_obj_t *parent = object->parent; parent != NULL;
            parent = parent->parent)
    {
        if (parent == root)
        {
            return true;
        }
    }
    return false;
}

static lv_obj_t *_fake_find_label(const lv_obj_t *root, const char *text)
{
    for (size_t index = 0U; index < FAKE_OBJECT_CAPACITY; ++index)
    {
        lv_obj_t *object = &s_objects[index];
        if (object->live && object->label &&
                _fake_is_descendant(object, root) &&
                strcmp(object->text, text) == 0)
        {
            return object;
        }
    }
    return NULL;
}

static lv_obj_t *_fake_button_for_label(const lv_obj_t *root,
                                        const char *label_text)
{
    lv_obj_t *label = _fake_find_label(root, label_text);
    assert(label != NULL);
    assert(label->parent != NULL);
    return label->parent;
}

static size_t _fake_callback_count(const lv_obj_t *object, void *user_data)
{
    size_t count = 0U;
    if (object == NULL || !object->live)
    {
        return 0U;
    }
    for (size_t index = 0U; index < FAKE_CALLBACK_CAPACITY; ++index)
    {
        if (object->callbacks[index].used &&
                object->callbacks[index].user_data == user_data)
        {
            ++count;
        }
    }
    return count;
}

static void _fake_fire(lv_obj_t *object, lv_event_code_t code)
{
    assert(object != NULL && object->live);
    for (size_t index = 0U; index < FAKE_CALLBACK_CAPACITY; ++index)
    {
        fake_callback_t callback = object->callbacks[index];
        if (!callback.used || callback.callback == NULL ||
                (callback.code != code && callback.code != LV_EVENT_ALL))
        {
            continue;
        }
        lv_event_t event =
        {
            .code = code,
            .target = object,
            .current_target = object,
            .user_data = callback.user_data,
            .indev = &s_indev,
            .stopped = false,
        };
        callback.callback(&event);
        if (event.stopped)
        {
            break;
        }
    }
}

static lv_timer_t *_fake_live_timer(void)
{
    for (size_t index = 0U; index < FAKE_TIMER_CAPACITY; ++index)
    {
        if (s_timers[index].live)
        {
            return &s_timers[index].base;
        }
    }
    return NULL;
}

static bool _fake_complete_animation(void *var)
{
    for (size_t index = 0U; index < FAKE_ANIM_CAPACITY; ++index)
    {
        if (!s_anim_live[index] || s_anims[index].var != var ||
                s_anims[index].completed_cb == NULL)
        {
            continue;
        }
        const lv_anim_t animation = s_anims[index];
        s_anim_live[index] = false;
        if (animation.exec_cb != NULL)
        {
            animation.exec_cb(animation.var, animation.end_value);
        }
        animation.completed_cb(&s_anims[index]);
        return true;
    }
    return false;
}

lv_obj_t *lv_obj_create(lv_obj_t *parent)
{
    return _fake_object_create(parent, false, false, false);
}

lv_obj_t *lv_button_create(lv_obj_t *parent)
{
    return _fake_object_create(parent, false, false, false);
}

lv_obj_t *lv_label_create(lv_obj_t *parent)
{
    return _fake_object_create(parent, true, false, false);
}

lv_obj_t *lv_image_create(lv_obj_t *parent)
{
    return _fake_object_create(parent, false, false, false);
}

lv_obj_t *lv_textarea_create(lv_obj_t *parent)
{
    return _fake_object_create(parent, false, true, false);
}

lv_obj_t *lv_keyboard_create(lv_obj_t *parent)
{
    return _fake_object_create(parent, false, false, true);
}

lv_obj_t *lv_obj_get_child(lv_obj_t *object, int32_t index)
{
    int32_t seen = 0;
    for (size_t scan = 0U; scan < FAKE_OBJECT_CAPACITY; ++scan)
    {
        if (s_objects[scan].live && s_objects[scan].parent == object)
        {
            if (seen == index)
            {
                return &s_objects[scan];
            }
            ++seen;
        }
    }
    return NULL;
}

uint32_t lv_obj_get_child_count(const lv_obj_t *object)
{
    uint32_t count = 0U;
    for (size_t scan = 0U; scan < FAKE_OBJECT_CAPACITY; ++scan)
    {
        if (s_objects[scan].live && s_objects[scan].parent == object)
        {
            ++count;
        }
    }
    return count;
}

void lv_obj_delete(lv_obj_t *object)
{
    if (object == NULL || !object->live)
    {
        return;
    }
    bool found = true;
    while (found)
    {
        found = false;
        for (size_t index = 0U; index < FAKE_OBJECT_CAPACITY; ++index)
        {
            if (s_objects[index].live && s_objects[index].parent == object)
            {
                lv_obj_delete(&s_objects[index]);
                found = true;
                break;
            }
        }
    }
    _fake_fire(object, LV_EVENT_DELETE);
    (void)lv_anim_delete(object, NULL);
    object->live = false;
}

void *lv_obj_add_event_cb(lv_obj_t *object, lv_event_cb_t callback,
                          lv_event_code_t code, void *user_data)
{
    assert(object != NULL && object->live);
    for (size_t index = 0U; index < FAKE_CALLBACK_CAPACITY; ++index)
    {
        if (!object->callbacks[index].used)
        {
            object->callbacks[index] = (fake_callback_t)
            {
                .used = true,
                .callback = callback,
                .code = code,
                .user_data = user_data,
            };
            return &object->callbacks[index];
        }
    }
    assert(false);
    return NULL;
}

uint32_t lv_obj_remove_event_cb(lv_obj_t *object, lv_event_cb_t callback)
{
    uint32_t removed = 0U;
    if (object == NULL)
    {
        return 0U;
    }
    for (size_t index = 0U; index < FAKE_CALLBACK_CAPACITY; ++index)
    {
        if (object->callbacks[index].used &&
                object->callbacks[index].callback == callback)
        {
            object->callbacks[index].used = false;
            ++removed;
        }
    }
    return removed;
}

uint32_t lv_obj_remove_event_cb_with_user_data(lv_obj_t *object,
        lv_event_cb_t callback, void *user_data)
{
    uint32_t removed = 0U;
    if (object == NULL)
    {
        return 0U;
    }
    for (size_t index = 0U; index < FAKE_CALLBACK_CAPACITY; ++index)
    {
        if (object->callbacks[index].used &&
                object->callbacks[index].callback == callback &&
                object->callbacks[index].user_data == user_data)
        {
            object->callbacks[index].used = false;
            ++removed;
        }
    }
    return removed;
}

void *lv_obj_remove_event_dsc(lv_obj_t *object, void *descriptor)
{
    (void)object;
    if (descriptor != NULL)
    {
        fake_callback_t *callback = descriptor;
        if (callback->used)
        {
            callback->used = false;
            return callback;
        }
    }
    return NULL;
}

lv_obj_t *lv_obj_get_parent(const lv_obj_t *object)
{
    return object != NULL ? object->parent : NULL;
}

void lv_obj_move_to_index(lv_obj_t *object, int32_t index)
{
    (void)object;
    (void)index;
}

bool lv_obj_is_clickable(const lv_obj_t *object)
{
    return object != NULL && (object->flags & LV_OBJ_FLAG_CLICKABLE) != 0U;
}

int32_t lv_obj_get_scroll_y(const lv_obj_t *object)
{
    (void)object;
    return 0;
}

int32_t lv_obj_get_y(const lv_obj_t *object)
{
    return object != NULL ? object->y : 0;
}

int32_t lv_obj_get_height(const lv_obj_t *object)
{
    return object != NULL ? object->height : 0;
}

void lv_obj_set_pos(lv_obj_t *object, int32_t x, int32_t y)
{
    (void)x;
    assert(object != NULL);
    object->y = y;
}

void lv_obj_scroll_to_view_recursive(lv_obj_t *object, int anim)
{
    (void)object;
    (void)anim;
}

void lv_obj_add_flag(lv_obj_t *object, uint32_t flag)
{
    assert(object != NULL);
    object->flags |= flag;
}

void lv_obj_remove_flag(lv_obj_t *object, uint32_t flag)
{
    assert(object != NULL);
    object->flags &= ~flag;
}

void lv_obj_add_state(lv_obj_t *object, uint32_t state)
{
    assert(object != NULL);
    object->state |= state;
}

void lv_obj_remove_state(lv_obj_t *object, uint32_t state)
{
    assert(object != NULL);
    object->state &= ~state;
}

bool lv_obj_has_state(const lv_obj_t *object, uint32_t state)
{
    return object != NULL && (object->state & state) != 0U;
}

bool lv_obj_is_valid(const lv_obj_t *object)
{
    return object != NULL && object->live;
}

void lv_obj_set_user_data(lv_obj_t *object, void *user_data)
{
    assert(object != NULL);
    object->user_data = user_data;
}

void *lv_obj_get_user_data(lv_obj_t *object)
{
    return object != NULL ? object->user_data : NULL;
}

void lv_obj_set_user_flag(lv_obj_t *object, uint32_t bit, bool value)
{
    assert(object != NULL);
    assert(bit < 32U);
    if (value)
    {
        object->user_flags |= (1UL << bit);
    }
    else
    {
        object->user_flags &= ~(1UL << bit);
    }
}

bool lv_obj_get_user_flag(const lv_obj_t *object, uint32_t bit)
{
    assert(bit < 32U);
    return object != NULL && ((object->user_flags >> bit) & 1UL) != 0U;
}

void lv_obj_remove_style(lv_obj_t *object, void *style, int selector)
{
    (void)object;
    (void)style;
    (void)selector;
}

void lv_obj_update_layout(lv_obj_t *object)
{
    (void)object;
}

void lv_obj_set_style_text_font(lv_obj_t *object, const lv_font_t *font,
                                int selector)
{
    (void)selector;
    assert(object != NULL);
    object->font = font;
}

void lv_obj_set_style_translate_y(lv_obj_t *object, int32_t value, int selector)
{
    (void)selector;
    assert(object != NULL);
    object->translate_y = value;
}

void lv_obj_set_style_opa(lv_obj_t *object, int value, int selector)
{
    (void)selector;
    assert(object != NULL);
    object->opacity = value;
}

void lv_label_set_text(lv_obj_t *label, const char *text)
{
    assert(label != NULL);
    (void)snprintf(label->text, sizeof(label->text), "%s",
                   text != NULL ? text : "");
}

const char *lv_label_get_text(const lv_obj_t *label)
{
    assert(label != NULL);
    return label->text;
}

static uint32_t _fake_utf8_chars(const char *text)
{
    uint32_t count = 0U;
    for (size_t offset = 0U; text[offset] != '\0'; ++count)
    {
        ++offset;
        while (text[offset] != '\0' &&
                (((unsigned char)text[offset] & 0xC0U) == 0x80U))
        {
            ++offset;
        }
    }
    return count;
}

static size_t _fake_utf8_offset(const char *text, uint32_t char_pos)
{
    size_t offset = 0U;
    for (uint32_t index = 0U; index < char_pos && text[offset] != '\0';
            ++index)
    {
        ++offset;
        while (text[offset] != '\0' &&
                (((unsigned char)text[offset] & 0xC0U) == 0x80U))
        {
            ++offset;
        }
    }
    return offset;
}

void lv_textarea_set_text(lv_obj_t *textarea, const char *text)
{
    assert(textarea != NULL && textarea->textarea);
    (void)snprintf(textarea->textarea_text, sizeof(textarea->textarea_text),
                   "%s", text != NULL ? text : "");
    textarea->cursor_pos = _fake_utf8_chars(textarea->textarea_text);
}

const char *lv_textarea_get_text(const lv_obj_t *textarea)
{
    assert(textarea != NULL && textarea->textarea);
    return textarea->textarea_text;
}

void lv_textarea_set_cursor_pos(lv_obj_t *textarea, int32_t pos)
{
    assert(textarea != NULL && textarea->textarea);
    const uint32_t length = _fake_utf8_chars(textarea->textarea_text);
    if (pos < 0)
    {
        pos = (int32_t)length + pos;
    }
    if (pos > (int32_t)length ||
            (uint32_t)pos == (uint32_t)LV_TEXTAREA_CURSOR_LAST)
    {
        pos = (int32_t)length;
    }
    textarea->cursor_pos = (uint32_t)pos;
}

uint32_t lv_textarea_get_cursor_pos(const lv_obj_t *textarea)
{
    assert(textarea != NULL && textarea->textarea);
    return textarea->cursor_pos;
}

void lv_textarea_add_text(lv_obj_t *textarea, const char *text)
{
    assert(textarea != NULL && textarea->textarea);
    if (text == NULL || text[0] == '\0')
    {
        return;
    }
    const size_t used = strlen(textarea->textarea_text);
    const size_t add = strlen(text);
    if (used + add >= sizeof(textarea->textarea_text))
    {
        return;
    }
    const size_t offset = _fake_utf8_offset(textarea->textarea_text,
                                            textarea->cursor_pos);
    memmove(textarea->textarea_text + offset + add,
            textarea->textarea_text + offset, used - offset + 1U);
    memcpy(textarea->textarea_text + offset, text, add);
    textarea->cursor_pos += _fake_utf8_chars(text);
}

void lv_textarea_delete_char(lv_obj_t *textarea)
{
    assert(textarea != NULL && textarea->textarea);
    if (textarea->cursor_pos == 0U)
    {
        return;
    }
    const uint32_t length = _fake_utf8_chars(textarea->textarea_text);
    if (textarea->cursor_pos > length)
    {
        textarea->cursor_pos = length;
    }
    if (textarea->cursor_pos == 0U)
    {
        return;
    }
    const size_t start = _fake_utf8_offset(textarea->textarea_text,
                                           textarea->cursor_pos - 1U);
    const size_t end = _fake_utf8_offset(textarea->textarea_text,
                                         textarea->cursor_pos);
    memmove(textarea->textarea_text + start,
            textarea->textarea_text + end,
            strlen(textarea->textarea_text + end) + 1U);
    --textarea->cursor_pos;
}

void lv_textarea_cursor_left(lv_obj_t *textarea)
{
    assert(textarea != NULL && textarea->textarea);
    if (textarea->cursor_pos > 0U)
    {
        --textarea->cursor_pos;
    }
}

void lv_textarea_cursor_right(lv_obj_t *textarea)
{
    assert(textarea != NULL && textarea->textarea);
    const uint32_t length = _fake_utf8_chars(textarea->textarea_text);
    if (textarea->cursor_pos < length)
    {
        ++textarea->cursor_pos;
    }
}

void lv_textarea_set_one_line(lv_obj_t *textarea, bool one_line)
{
    assert(textarea != NULL && textarea->textarea);
    textarea->one_line = one_line;
}

void lv_textarea_set_max_length(lv_obj_t *textarea, uint32_t length)
{
    assert(textarea != NULL);
    textarea->max_length = length;
}

void lv_textarea_set_password_mode(lv_obj_t *textarea, bool enabled)
{
    (void)textarea;
    (void)enabled;
}

void lv_textarea_set_password_show_time(lv_obj_t *textarea, uint32_t time)
{
    (void)textarea;
    (void)time;
}

void lv_textarea_set_placeholder_text(lv_obj_t *textarea, const char *text)
{
    (void)textarea;
    (void)text;
}

void lv_keyboard_set_map(lv_obj_t *keyboard, lv_keyboard_mode_t mode,
                         const char *const map[],
                         const lv_buttonmatrix_ctrl_t ctrl_map[])
{
    (void)keyboard;
    (void)mode;
    (void)map;
    (void)ctrl_map;
}

void lv_keyboard_set_mode(lv_obj_t *keyboard, lv_keyboard_mode_t mode)
{
    (void)keyboard;
    (void)mode;
}

void lv_keyboard_set_textarea(lv_obj_t *keyboard, lv_obj_t *textarea)
{
    assert(keyboard != NULL);
    keyboard->keyboard_target = textarea;
}

void lv_keyboard_def_event_cb(lv_event_t *event)
{
    (void)event;
}

uint32_t lv_buttonmatrix_get_selected_button(const lv_obj_t *object)
{
    return object != NULL ? object->selected_button :
           LV_BUTTONMATRIX_BUTTON_NONE;
}

const char *lv_buttonmatrix_get_button_text(const lv_obj_t *object,
        uint32_t button)
{
    (void)object;
    (void)button;
    return NULL;
}

lv_event_code_t lv_event_get_code(lv_event_t *event)
{
    return event->code;
}

void *lv_event_get_user_data(lv_event_t *event)
{
    return event->user_data;
}

lv_obj_t *lv_event_get_target(lv_event_t *event)
{
    return event->target;
}

lv_obj_t *lv_event_get_current_target(lv_event_t *event)
{
    return event->current_target;
}

lv_indev_t *lv_event_get_indev(lv_event_t *event)
{
    return event != NULL ? event->indev : NULL;
}

lv_result_t lv_obj_send_event(lv_obj_t *object, lv_event_code_t code,
                              void *param)
{
    (void)object;
    (void)param;
    s_last_sent_event = code;
    return LV_RESULT_OK;
}

void lv_indev_get_point(const lv_indev_t *indev, lv_point_t *point)
{
    (void)indev;
    assert(point != NULL);
    point->x = 0;
    point->y = 0;
}

void lv_indev_wait_release(lv_indev_t *indev)
{
    (void)indev;
}

lv_timer_t *lv_timer_create(void (*callback)(lv_timer_t *timer),
                            uint32_t period_ms, void *user_data)
{
    if (s_timer_next >= FAKE_TIMER_CAPACITY)
    {
        return NULL;
    }
    fake_timer_t *timer = &s_timers[s_timer_next++];
    *timer = (fake_timer_t)
    {
        .live = true,
        .base =
        {
            .callback = callback,
            .user_data = user_data,
            .period_ms = period_ms,
            .paused = false,
        },
    };
    return &timer->base;
}

void lv_timer_delete(lv_timer_t *timer)
{
    if (timer != NULL)
    {
        ((fake_timer_t *)timer)->live = false;
    }
}

void lv_timer_pause(lv_timer_t *timer)
{
    if (timer != NULL)
    {
        timer->paused = true;
    }
}

void lv_timer_resume(lv_timer_t *timer)
{
    if (timer != NULL)
    {
        timer->paused = false;
    }
}

void lv_timer_step(lv_timer_t *timer)
{
    if (timer == NULL || !((fake_timer_t *)timer)->live)
    {
        return;
    }
    void (*callback)(lv_timer_t *timer) = timer->callback;
    if (callback != NULL)
    {
        callback(timer);
    }
}

void *lv_timer_get_user_data(lv_timer_t *timer)
{
    return timer != NULL ? timer->user_data : NULL;
}

void lv_timer_reset_all(void)
{
    memset(s_timers, 0, sizeof(s_timers));
}

void lv_anim_init(lv_anim_t *animation)
{
    assert(animation != NULL);
    memset(animation, 0, sizeof(*animation));
}

void lv_anim_set_var(lv_anim_t *animation, void *var)
{
    animation->var = var;
}

void lv_anim_set_values(lv_anim_t *animation, int32_t start, int32_t end)
{
    animation->start_value = start;
    animation->end_value = end;
    animation->current_value = start;
}

void lv_anim_set_duration(lv_anim_t *animation, uint32_t duration)
{
    animation->duration = duration;
}

void lv_anim_set_exec_cb(lv_anim_t *animation,
                         void (*exec_cb)(void *object, int32_t value))
{
    animation->exec_cb = exec_cb;
}

void lv_anim_set_path_cb(lv_anim_t *animation,
                         int32_t (*path_cb)(const lv_anim_t *animation))
{
    animation->path_cb = path_cb;
}

void lv_anim_set_completed_cb(lv_anim_t *animation,
                              void (*completed_cb)(lv_anim_t *animation))
{
    animation->completed_cb = completed_cb;
}

void *lv_anim_start(const lv_anim_t *animation)
{
    assert(animation != NULL);
    for (size_t index = 0U; index < FAKE_ANIM_CAPACITY; ++index)
    {
        if (!s_anim_live[index])
        {
            s_anims[index] = *animation;
            s_anim_live[index] = true;
            return &s_anims[index];
        }
    }
    return NULL;
}

bool lv_anim_delete(void *var, void (*exec_cb)(void *object, int32_t value))
{
    bool removed = false;
    for (size_t index = 0U; index < FAKE_ANIM_CAPACITY; ++index)
    {
        if (s_anim_live[index] && s_anims[index].var == var &&
                (exec_cb == NULL || s_anims[index].exec_cb == exec_cb))
        {
            s_anim_live[index] = false;
            removed = true;
        }
    }
    return removed;
}

int32_t lv_anim_path_ease_in(const lv_anim_t *animation)
{
    (void)animation;
    return 0;
}

int32_t lv_anim_path_ease_out(const lv_anim_t *animation)
{
    (void)animation;
    return 0;
}

void lv_image_set_src(lv_obj_t *object, const lv_image_dsc_t *source)
{
    assert(object != NULL);
    object->image_src = source;
}

void lv_image_set_scale(lv_obj_t *object, uint32_t scale)
{
    (void)scale;
    assert(object != NULL);
    ++object->image_scale_calls;
}

static unsigned s_back_requests;

esp_err_t app_manager_navigate_async(const app_manager_nav_request_t *request,
                                     app_manager_nav_completion_cb_t completion, void *context)
{
    assert(request->operation == APP_MANAGER_NAV_OP_BACK);
    ++s_back_requests;
    completion(ESP_OK, context);
    return ESP_OK;
}

const lv_font_t *app_manager_get_font(app_theme_font_id_t id)
{
    (void)id;
    return &s_font;
}

static bool s_image_lookup_enabled;
static uint32_t s_image_lookups[8];
static size_t s_image_lookup_count;
static const lv_image_dsc_t *s_variant_image;
static const lv_image_dsc_t *s_base_image;

static void _fake_image_reset(void)
{
    s_image_lookup_enabled = false;
    s_image_lookup_count = 0U;
    s_variant_image = NULL;
    s_base_image = NULL;
}

esp_err_t app_manager_get_image(uint32_t semantic_id,
                                const lv_image_dsc_t **image)
{
    if (!s_image_lookup_enabled)
    {
        if (image != NULL)
        {
            *image = NULL;
        }
        return ESP_ERR_NOT_FOUND;
    }
    assert(image != NULL);
    assert(s_image_lookup_count < sizeof(s_image_lookups) / sizeof(s_image_lookups[0]));
    s_image_lookups[s_image_lookup_count++] = semantic_id;
    if (s_variant_image != NULL &&
            semantic_id == APP_MANAGER_IMAGE_VARIANT(APP_MANAGER_IMAGE_UI_VOLUME, 24U))
    {
        *image = s_variant_image;
        return ESP_OK;
    }
    if (s_base_image != NULL && semantic_id == APP_MANAGER_IMAGE_UI_VOLUME)
    {
        *image = s_base_image;
        return ESP_OK;
    }
    *image = NULL;
    return ESP_ERR_NOT_FOUND;
}

void app_manager_this_page_bind_back(lv_obj_t *button)
{
    lv_obj_set_hidden(button, true);
}

lv_obj_t *app_manager_this_page_screen(void)
{
    return &s_screen;
}

int32_t lv_font_get_glyph_width(const lv_font_t *font, uint32_t letter,
                                uint32_t letter_next)
{
    (void)font;
    (void)letter;
    (void)letter_next;
    return 10;
}

int32_t lv_obj_get_content_width(const lv_obj_t *object)
{
    (void)object;
    return 0;
}

const lv_font_t *lv_obj_get_style_text_font(const lv_obj_t *object,
        int selector)
{
    (void)selector;
    return object != NULL ? object->font : NULL;
}

int32_t lv_obj_get_style_text_letter_space(const lv_obj_t *object,
        int selector)
{
    (void)object;
    (void)selector;
    return 0;
}

void *lv_malloc(size_t size)
{
    return malloc(size);
}

void lv_free(void *memory)
{
    free(memory);
}

static void _test_pull_refresh(void)
{
    _fake_reset();
    app_ui_page_t home;
    app_ui_page_create_home(&home);
    assert(home.root != NULL && home.root == home.content);
    app_ui_pull_refresh_t pull;
    memset(&pull, 0xA5, sizeof(pull));
    app_ui_pull_refresh_attach(&pull, &home, NULL, NULL);
    assert(pull.root == NULL && pull.hint == NULL && !pull.attached);
    app_ui_pull_refresh_resume(&pull);
    assert(!pull.attached);
    app_ui_page_destroy(&home);

    _fake_reset();
    app_ui_page_t page;
    app_ui_page_create(&page, "返回测试", true);
    assert(lv_obj_get_child_count(page.header) == 2U);
    assert(lv_obj_get_parent(page.header) == page.content);
    assert(lv_obj_get_child(page.header, 0) == page.back);
    assert((page.back->flags & LV_OBJ_FLAG_HIDDEN) != 0U);
    lv_obj_set_hidden(page.back, false);
    _fake_fire(page.back, LV_EVENT_CLICKED);
    assert(s_back_requests == 1U);
    app_ui_page_destroy(&page);
    app_ui_page_create(&page, "测试", false);
    assert(lv_obj_get_child_count(page.header) == 1U);
    memset(&pull, 0xA5, sizeof(pull));
    app_ui_pull_refresh_attach(&pull, &page, NULL, NULL);
    assert(pull.root == page.root && pull.content == page.content);
    assert(pull.header == NULL);
    assert(pull.hint != NULL && pull.hint_label != NULL);
    assert(!pull.attached && !lv_obj_is_clickable(page.root));
    app_ui_pull_refresh_resume(&pull);
    assert(pull.attached && pull.root_event != NULL &&
           pull.content_event != NULL);
    assert(lv_obj_is_clickable(page.root));
    assert(_fake_callback_count(page.root, &pull) == 1U);
    assert(_fake_callback_count(page.content, &pull) == 1U);

    /* A repeated resume is a no-op and must not duplicate handlers. */
    app_ui_pull_refresh_resume(&pull);
    assert(_fake_callback_count(page.root, &pull) == 1U);
    assert(_fake_callback_count(page.content, &pull) == 1U);

    app_ui_pull_refresh_pause(&pull);
    assert(!pull.attached && !lv_obj_is_clickable(page.root));
    assert(_fake_callback_count(page.root, &pull) == 0U);
    assert(_fake_callback_count(page.content, &pull) == 0U);
    app_ui_pull_refresh_detach(&pull);
    assert(pull.root == NULL && !pull.attached);
    app_ui_page_destroy(&page);
}

static void _test_toast(void)
{
    _fake_reset();
    lv_obj_t *parent = lv_obj_create(NULL);
    assert(parent != NULL);
    lv_obj_t *toast = app_ui_toast_show(parent, "已保存");
    assert(toast != NULL && lv_obj_is_valid(toast));
    assert(lv_obj_get_user_flag(toast, 0U));
    assert(lv_obj_get_child_count(parent) == 1U);
    lv_timer_t *first_timer = _fake_live_timer();
    assert(first_timer != NULL);
    assert(lv_timer_get_user_data(first_timer) == toast);

    lv_obj_t *same = app_ui_toast_show(parent, "再次保存");
    assert(same == toast);
    assert(lv_obj_get_child_count(parent) == 1U);
    assert(strcmp(lv_label_get_text(lv_obj_get_child(toast, 0)),
                  "再次保存") == 0);
    lv_timer_t *timer = _fake_live_timer();
    assert(timer != NULL && timer != first_timer);

    lv_timer_step(timer);
    assert(_fake_live_timer() == NULL);
    assert(lv_obj_is_valid(toast));
    assert(_fake_complete_animation(toast));
    assert(!lv_obj_is_valid(toast));
    lv_obj_delete(parent);
}

static void _test_ime(void)
{
    _fake_reset();
    app_ui_page_t page;
    app_ui_page_create(&page, "输入", false);
    app_ui_ime_t ime;
    assert(app_ui_ime_create(&page, &ime) == ESP_OK);
    assert(ime.host != NULL);
    assert((ime.host->flags & LV_OBJ_FLAG_HIDDEN) != 0U);

    lv_obj_t *field_parent = lv_obj_create(page.content);
    assert(field_parent != NULL);
    app_ui_ime_textarea_config_t config =
    {
        .max_bytes = 32U,
        .allow_chinese = true,
        .default_language = APP_UI_IME_LANGUAGE_ZH,
    };
    lv_obj_t *textarea = app_ui_ime_add_textarea(&ime, field_parent, &config);
    assert(textarea != NULL && ime.binding_count == 1U);
    assert(textarea->one_line);
    lv_obj_add_state(textarea, LV_STATE_DISABLED);
    _fake_fire(textarea, LV_EVENT_FOCUSED);
    _fake_fire(textarea, LV_EVENT_CLICKED);
    assert(!ime.visible && ime.active_textarea == NULL);
    lv_obj_remove_state(textarea, LV_STATE_DISABLED);
    app_ui_ime_show_for(&ime, textarea);
    assert(ime.visible && ime.language_zh);
    assert((ime.host->flags & LV_OBJ_FLAG_HIDDEN) == 0U);

    lv_obj_t *two = _fake_button_for_label(ime.k9_pad, "2");
    _fake_fire(two, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 1U);
    assert(ime.t9_alternative_count > 0U && ime.t9_candidate_count > 0U);
    _fake_fire(two, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 2U);
    assert(ime.t9_alternative_count > 0U && ime.t9_candidate_count > 0U);
    assert(strcmp(lv_label_get_text(ime.composition_label), "") != 0);

    lv_obj_t *backspace = _fake_button_for_label(ime.k9_pad,
        LV_SYMBOL_BACKSPACE);
    _fake_fire(backspace, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 1U);
    _fake_fire(backspace, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 0U);
    /* Popping the last digit must not leave the 16-entry empty-prefix list. */
    assert(ime.t9_alternative_count == 0U);
    assert(ime.t9_candidate_count == 0U);
    assert(ime.t9_candidates[0] == '\0');

    /* All rows share a single index space. The last partial page keeps
     * its empty slots inert, even after a trip back to the first page. */
    _fake_fire(two, LV_EVENT_CLICKED);
    _fake_fire(two, LV_EVENT_CLICKED);
    _fake_fire(ime.candidate_expand_button, LV_EVENT_CLICKED);
    assert(ime.t9_expanded && (ime.k9_pad->flags & LV_OBJ_FLAG_HIDDEN) != 0U);
    assert(!lv_obj_is_clickable(ime.candidate_expanded_prev));
    assert(lv_obj_is_clickable(ime.candidate_expanded_next));
    for (size_t i = 0U; i < APP_UI_IME_COMPACT_COLUMNS; ++i)
    {
        assert((uintptr_t)lv_obj_get_user_data(ime.candidate_buttons[i]) == i + 1U);
    }
    for (size_t i = 0U; i < APP_UI_IME_CANDIDATE_ROWS * APP_UI_IME_CANDIDATE_COLUMNS; ++i)
    {
        assert((uintptr_t)lv_obj_get_user_data(ime.candidate_expanded_buttons[i]) ==
               APP_UI_IME_COMPACT_COLUMNS + i + 1U);
    }
    _fake_fire(ime.candidate_expanded_next, LV_EVENT_CLICKED);
    assert(!lv_obj_is_clickable(ime.candidate_expanded_next));
    assert(!lv_obj_is_clickable(ime.candidate_buttons[2]));
    assert(!lv_obj_is_clickable(ime.candidate_expanded_buttons[0]));
    _fake_fire(ime.candidate_expanded_prev, LV_EVENT_CLICKED);
    assert(ime.t9_expanded_page == 0U && lv_obj_is_clickable(ime.candidate_buttons[2]));
    _fake_fire(ime.candidate_expanded_next, LV_EVENT_CLICKED);
    _fake_fire(ime.candidate_buttons[1], LV_EVENT_CLICKED);
    assert(strcmp(lv_textarea_get_text(textarea), "擦") == 0);
    assert(!ime.t9_expanded && (ime.k9_pad->flags & LV_OBJ_FLAG_HIDDEN) == 0U);
    lv_textarea_set_text(textarea, "");

    /* A failed commit must not let the pending space reach the field. */
    ime.t9_digit_count = 1U;
    ime.t9_digits[0] = '2';
    ime.t9_digits[1] = '\0';
    ime.t9_candidates[0] = '\0';
    ime.t9_candidate_count = 0U;
    ime.t9_alternative_count = 0U;
    lv_obj_t *space = _fake_button_for_label(ime.k9_bottom_bar, "空格");
    _fake_fire(space, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 0U);
    assert(strcmp(lv_textarea_get_text(textarea), "") == 0);
    assert(_fake_callback_count(page.content, &ime) > 0U);
    assert(_fake_callback_count(textarea, &ime) > 0U);

    /* Public commit commits the first Chinese candidate and keeps the
     * keyboard open; failure retains the pending composition. */
    app_ui_ime_show_for(&ime, textarea);
    _fake_fire(two, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 1U && ime.t9_candidate_count > 0U);
    char candidate[8];
    const unsigned char lead = (unsigned char)ime.t9_candidates[0];
    size_t candidate_bytes = 1U;
    if ((lead & 0xE0U) == 0xC0U)
    {
        candidate_bytes = 2U;
    }
    else if ((lead & 0xF0U) == 0xE0U)
    {
        candidate_bytes = 3U;
    }
    else if ((lead & 0xF8U) == 0xF0U)
    {
        candidate_bytes = 4U;
    }
    assert(candidate_bytes < sizeof(candidate));
    memcpy(candidate, ime.t9_candidates, candidate_bytes);
    candidate[candidate_bytes] = '\0';

    lv_obj_t *active = ime.active_textarea;
    assert(active == textarea);
    ime.active_textarea = NULL;
    assert(!app_ui_ime_commit(&ime));
    assert(ime.t9_digit_count == 1U && ime.t9_digits[0] == '2');
    assert(ime.t9_candidate_count > 0U);
    assert(ime.visible && (ime.host->flags & LV_OBJ_FLAG_HIDDEN) == 0U);
    assert(strcmp(lv_textarea_get_text(textarea), "") == 0);
    ime.active_textarea = active;

    assert(app_ui_ime_commit(&ime));
    assert(ime.t9_digit_count == 0U && ime.t9_candidate_count == 0U);
    assert(strcmp(lv_textarea_get_text(textarea), candidate) == 0);
    assert(ime.visible && (ime.host->flags & LV_OBJ_FLAG_HIDDEN) == 0U);
    assert(app_ui_ime_commit(&ime));
    assert(strcmp(lv_textarea_get_text(textarea), candidate) == 0);

    /* Hide continues to discard an uncommitted composition. */
    lv_textarea_set_text(textarea, "");
    _fake_fire(two, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 1U);
    app_ui_ime_hide(&ime);
    assert(ime.t9_digit_count == 0U && !ime.visible);
    assert(strcmp(lv_textarea_get_text(textarea), "") == 0);

    app_ui_ime_textarea_config_t multiline_config =
    {
        .max_bytes = 2048U,
        .allow_chinese = true,
        .default_language = APP_UI_IME_LANGUAGE_ZH,
        .multiline = true,
        .enter_newline = true,
    };
    lv_obj_t *field_multi = app_ui_ime_add_textarea(&ime, field_parent,
        &multiline_config);
    assert(field_multi != NULL && ime.binding_count == 2U);
    assert(!field_multi->one_line);
    app_ui_ime_show_for(&ime, field_multi);
    assert(ime.visible && ime.language_zh &&
           ime.active_textarea == field_multi);
    assert(_fake_find_label(ime.k9_bottom_bar, "换行") != NULL);
    assert(_fake_find_label(ime.k9_bottom_bar, LV_SYMBOL_OK) == NULL);
    _fake_fire(two, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 1U && ime.t9_candidate_count > 0U);
    lv_obj_t *multi_newline = _fake_button_for_label(ime.k9_bottom_bar,
        "换行");
    s_last_sent_event = -1;
    _fake_fire(multi_newline, LV_EVENT_CLICKED);
    assert(s_last_sent_event == LV_EVENT_READY);
    assert(ime.t9_digit_count == 1U);
    assert(strcmp(lv_textarea_get_text(field_multi), "") == 0);
    assert(app_ui_ime_commit(&ime));
    assert(ime.t9_digit_count == 0U);
    assert(strcmp(lv_textarea_get_text(field_multi), candidate) == 0);

    char long_text[2100];
    memset(long_text, 'a', 2045U);
    memcpy(long_text + 2045U, "中文", 6U);
    long_text[2051U] = '\0';
    app_ui_ime_textarea_config_t cap_config =
    {
        .initial_text = long_text,
        .max_bytes = 2048U,
        .allow_chinese = true,
        .default_language = APP_UI_IME_LANGUAGE_ZH,
        .multiline = true,
    };
    lv_obj_t *cap_field = app_ui_ime_add_textarea(&ime, field_parent,
        &cap_config);
    assert(cap_field != NULL && ime.binding_count == 3U);
    assert(!cap_field->one_line);
    const char *capped = lv_textarea_get_text(cap_field);
    assert(strlen(capped) == 2048U);
    assert(memcmp(capped, long_text, 2045U) == 0);
    assert((unsigned char)capped[2045] == 0xE4U &&
           (unsigned char)capped[2046] == 0xB8U &&
           (unsigned char)capped[2047] == 0xADU);
    assert(capped[2048] == '\0');
    app_ui_ime_show_for(&ime, cap_field);
    assert(_fake_find_label(ime.k9_bottom_bar, LV_SYMBOL_OK) != NULL);
    assert(_fake_find_label(ime.k9_bottom_bar, "换行") == NULL);
    lv_obj_t *cap_space = _fake_button_for_label(ime.k9_bottom_bar, "空格");
    _fake_fire(cap_space, LV_EVENT_CLICKED);
    assert(strlen(lv_textarea_get_text(cap_field)) == 2048U);
    assert((unsigned char)capped[2047] == 0xADU);

    char cap_before[2049];
    memcpy(cap_before, lv_textarea_get_text(cap_field), 2049U);

    /* A middle insertion that exceeds the byte budget must not remove the
     * tail. Space, committed Chinese candidates and direct newline insertion
     * all keep the original 2048 bytes intact. */
    lv_textarea_set_cursor_pos(cap_field, 100);
    _fake_fire(cap_space, LV_EVENT_CLICKED);
    assert(strcmp(lv_textarea_get_text(cap_field), cap_before) == 0);
    assert(lv_textarea_get_cursor_pos(cap_field) == 100U);

    lv_obj_t *cap_two = _fake_button_for_label(ime.k9_pad, "2");
    _fake_fire(cap_two, LV_EVENT_CLICKED);
    assert(ime.t9_digit_count == 1U);
    const size_t pending_bytes = app_ui_ime_pending_commit_bytes(&ime);
    assert(pending_bytes > 0U && pending_bytes <= 4U);
    lv_textarea_set_cursor_pos(cap_field, 100);
    assert(!app_ui_ime_commit(&ime));
    assert(app_ui_ime_pending_commit_bytes(&ime) == pending_bytes);
    assert(ime.t9_digit_count == 1U);
    assert(strcmp(lv_textarea_get_text(cap_field), cap_before) == 0);
    app_ui_ime_hide(&ime);

    lv_textarea_set_cursor_pos(cap_field, 100);
    lv_textarea_add_text(cap_field, "\n");
    _fake_fire(cap_field, LV_EVENT_VALUE_CHANGED);
    assert(strcmp(lv_textarea_get_text(cap_field), cap_before) == 0);
    assert(lv_textarea_get_cursor_pos(cap_field) == 100U);
    assert((unsigned char)lv_textarea_get_text(cap_field)[2047] == 0xADU);

    lv_obj_t *host = ime.host;
    lv_obj_t *expanded = ime.candidate_expanded;
    app_ui_ime_destroy(&ime);
    assert(ime.page == NULL && ime.host == NULL &&
           ime.binding_count == 0U);
    assert(_fake_callback_count(page.content, &ime) == 0U);
    assert(_fake_callback_count(textarea, &ime) == 0U);
    assert(_fake_callback_count(field_multi, &ime) == 0U);
    assert(_fake_callback_count(cap_field, &ime) == 0U);
    assert(!lv_obj_is_valid(host) && !lv_obj_is_valid(expanded));
    app_ui_page_destroy(&page);
}

static void _test_root_controls(void)
{
    _fake_reset();
    lv_obj_t *root = app_ui_root_create(&s_screen, 0x000000U);
    assert(root != NULL && lv_obj_get_parent(root) == &s_screen);

    lv_obj_t *back = app_ui_back_create(root, 0xFFFFFFU);
    assert(back != NULL && lv_obj_is_clickable(back));
    const unsigned before = s_back_requests;
    _fake_fire(back, LV_EVENT_CLICKED);
    assert(s_back_requests == before + 1U);

    lv_obj_t *modal = app_ui_modal_create(root);
    assert(modal != NULL && lv_obj_is_clickable(modal));
    assert(lv_obj_get_user_flag(modal, 1U));

    lv_obj_t *sheet = app_ui_sheet_open(root, "Title", NULL);
    assert(sheet != NULL);
    lv_obj_t *panel = app_ui_sheet_panel(sheet);
    assert(panel != NULL && lv_obj_get_parent(panel) == sheet);
    lv_obj_delete(root);
}

static void _test_page_palette(void)
{
    static const app_ui_palette_t local_palette =
    {
        .background = 0x101112U,
        .surface = 0x202122U,
        .sheet = 0x303132U,
        .pressed = 0x404142U,
        .ink = 0x505152U,
        .muted = 0x606162U,
        .accent = 0x707172U,
    };
    _fake_reset();

    lv_obj_t *sibling = app_ui_root_create(&s_screen, 0x000000U);
    assert(sibling != NULL);
    const app_ui_palette_t *system_palette = app_ui_palette_for(sibling);
    assert(system_palette != NULL && system_palette != &local_palette);

    app_ui_page_t page;
    app_ui_page_create(&page, "Palette", false);
    assert(page.root != NULL);
    app_ui_page_set_palette(&page, &local_palette);
    assert(app_ui_palette_for(page.root) == &local_palette);

    int unrelated_id = 0;
    lv_obj_t *row = lv_obj_create(page.content);
    assert(row != NULL);
    lv_obj_set_user_data(row, &unrelated_id);
    lv_obj_t *descendant = lv_obj_create(row);
    assert(descendant != NULL);
    assert(app_ui_palette_for(descendant) == &local_palette);

    lv_obj_t *sheet = app_ui_sheet_open(page.root, "Palette sheet", NULL);
    assert(sheet != NULL);
    lv_obj_t *panel = app_ui_sheet_panel(sheet);
    assert(panel != NULL);
    assert(app_ui_palette_for(panel) == &local_palette);

    assert(app_ui_palette_for(sibling) == system_palette);

    app_ui_page_destroy(&page);
    assert(app_ui_palette_for(sibling) == system_palette);

    lv_obj_delete(sibling);
}

static void _test_image_artwork(void)
{
    const uint32_t variant_id = APP_MANAGER_IMAGE_VARIANT(APP_MANAGER_IMAGE_UI_VOLUME, 24U);
    lv_image_dsc_t variant_dsc = { .header = { .w = 21U } };
    lv_image_dsc_t base_dsc = { .header = { .w = 24U } };

    /* Native 24-slot artwork is used directly without scaling on P4. */
    _fake_reset();
    _fake_image_reset();
    s_image_lookup_enabled = true;
    s_variant_image = &variant_dsc;
    lv_obj_t *parent = lv_obj_create(NULL);
    lv_obj_t *image = app_ui_image(parent, APP_MANAGER_IMAGE_UI_VOLUME, LV_SYMBOL_OK, 24);
    assert(image != NULL && !image->label);
    assert(image->image_src == &variant_dsc);
    assert(image->image_src->header.w == 21U);
    assert(image->image_scale_calls == 0U);
    assert(s_image_lookup_count == 1U && s_image_lookups[0] == variant_id);

    /* A missing size variant falls back to the primary export. */
    _fake_image_reset();
    s_image_lookup_enabled = true;
    s_base_image = &base_dsc;
    image = app_ui_image(parent, APP_MANAGER_IMAGE_UI_VOLUME, LV_SYMBOL_OK, 24);
    assert(image != NULL && image->image_src == &base_dsc);
    assert(image->image_scale_calls == 0U);
    assert(s_image_lookup_count == 2U && s_image_lookups[0] == variant_id &&
           s_image_lookups[1] == APP_MANAGER_IMAGE_UI_VOLUME);

    /* Missing artwork uses the label fallback, and zero skips lookup. */
    _fake_image_reset();
    s_image_lookup_enabled = true;
    image = app_ui_image(parent, APP_MANAGER_IMAGE_UI_VOLUME, LV_SYMBOL_OK, 24);
    assert(image != NULL && image->label);
    assert(strcmp(lv_label_get_text(image), LV_SYMBOL_OK) == 0);
    _fake_image_reset();
    s_image_lookup_enabled = true;
    image = app_ui_image(parent, 0U, LV_SYMBOL_OK, 24);
    assert(image != NULL && image->label);
    assert(s_image_lookup_count == 0U);
    _fake_image_reset();
    lv_obj_delete(parent);
}

int main(void)
{
    _test_image_artwork();
    _test_pull_refresh();
    _test_toast();
    _test_ime();
    _test_root_controls();
    _test_page_palette();
    puts("app UI runtime tests passed");
    return 0;
}
