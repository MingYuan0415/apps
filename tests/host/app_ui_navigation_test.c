#include "app_ui.h"
#include "app_ui_theme.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_QUEUE_CAPACITY 24U
#define TEST_OBJECT_CAPACITY 192U

struct lv_obj_t
{
    void *user_data;
    bool live;
    bool label;
    bool explicit_font;
    uint32_t flags;
    uint32_t state;
    int32_t height;
    int32_t min_height;
    int32_t flex_main;
    int32_t flex_cross;
    int32_t flex_track;
    lv_obj_t *parent;
    const lv_font_t *font;
    char text[32];
};

struct lv_event_t
{
    lv_event_code_t code;
    lv_obj_t *target;
    void *user_data;
};

typedef struct test_command
{
    app_manager_nav_request_t request;
    char app_id[APP_MANAGER_ID_BYTES];
    char page_id[APP_MANAGER_ID_BYTES];
    app_manager_nav_completion_cb_t completion;
    void *completion_context;
} test_command_t;

static test_command_t s_commands[TEST_QUEUE_CAPACITY];
static size_t s_command_count;
static bool s_reject_next;
static app_manager_nav_operation_t s_last_operation;
static char s_last_app_id[APP_MANAGER_ID_BYTES];
static char s_last_page_id[APP_MANAGER_ID_BYTES];
static unsigned s_execute_count;
static unsigned s_completion_count;
static esp_err_t s_completion_result;
static lv_obj_t s_screen;
static lv_obj_t s_objects[TEST_OBJECT_CAPACITY];

static lv_obj_t *_test_object_create(lv_obj_t *parent, bool label)
{
    for (size_t index = 0U; index < TEST_OBJECT_CAPACITY; ++index)
    {
        if (!s_objects[index].live)
        {
            s_objects[index] = (lv_obj_t)
            {
                .live = true,
                .label = label,
                .flags = label ? 0U : LV_OBJ_FLAG_CLICKABLE,
                .parent = parent,
            };
            return &s_objects[index];
        }
    }
    assert(false);
    return NULL;
}

static lv_obj_t *_test_label_object(const char *text)
{
    for (size_t index = 0U; index < TEST_OBJECT_CAPACITY; ++index)
    {
        if (s_objects[index].live && s_objects[index].label &&
                strcmp(s_objects[index].text, text) == 0)
        {
            return &s_objects[index];
        }
    }
    assert(false);
    return NULL;
}

static int32_t _test_label_height(const char *text)
{
    for (size_t index = 0U; index < TEST_OBJECT_CAPACITY; ++index)
    {
        if (s_objects[index].live && s_objects[index].label &&
                strcmp(s_objects[index].text, text) == 0)
        {
            return s_objects[index].height;
        }
    }
    assert(false);
    return 0;
}

static size_t _test_explicit_font_count(const char *text,
                                        const lv_font_t *font)
{
    size_t count = 0U;
    for (size_t index = 0U; index < TEST_OBJECT_CAPACITY; ++index)
    {
        if (s_objects[index].live && s_objects[index].label &&
                s_objects[index].explicit_font &&
                s_objects[index].font == font &&
                strcmp(s_objects[index].text, text) == 0)
        {
            ++count;
        }
    }
    return count;
}

lv_timer_t *lv_timer_create(void (*callback)(lv_timer_t *timer),
                            uint32_t period_ms, void *user_data)
{
    lv_timer_t *timer = calloc(1U, sizeof(*timer));
    assert(timer != NULL);
    timer->callback = callback;
    timer->period_ms = period_ms;
    timer->user_data = user_data;
    return timer;
}

void lv_timer_delete(lv_timer_t *timer)
{
    free(timer);
}

void lv_timer_pause(lv_timer_t *timer)
{
    if (timer != NULL)
    {
        timer->paused = true;
    }
}

lv_obj_t *lv_obj_create(lv_obj_t *parent)
{
    return _test_object_create(parent, false);
}

lv_obj_t *lv_button_create(lv_obj_t *parent)
{
    return _test_object_create(parent, false);
}

lv_obj_t *lv_label_create(lv_obj_t *parent)
{
    return _test_object_create(parent, true);
}

lv_obj_t *lv_arc_create(lv_obj_t *parent)
{
    return _test_object_create(parent, false);
}

lv_obj_t *lv_switch_create(lv_obj_t *parent)
{
    return _test_object_create(parent, false);
}

void lv_arc_set_bg_angles(lv_obj_t *object, int32_t start, int32_t end)
{
    (void)object;
    (void)start;
    (void)end;
}

void lv_arc_set_angles(lv_obj_t *object, int32_t start, int32_t end)
{
    (void)object;
    (void)start;
    (void)end;
}

void lv_arc_set_rotation(lv_obj_t *object, int32_t rotation)
{
    (void)object;
    (void)rotation;
}

void lv_obj_remove_style(lv_obj_t *object, void *style, int selector)
{
    (void)object;
    (void)style;
    (void)selector;
}

void lv_obj_set_height(lv_obj_t *object, int32_t height)
{
    assert(object != NULL);
    object->height = height;
}

void lv_obj_set_style_min_height(lv_obj_t *object, int32_t height,
                                 int selector)
{
    assert(object != NULL);
    assert(selector == 0);
    object->min_height = height;
}

void lv_obj_set_flex_align(lv_obj_t *object, int main_place,
                           int cross_place, int track_place)
{
    assert(object != NULL);
    object->flex_main = main_place;
    object->flex_cross = cross_place;
    object->flex_track = track_place;
}

lv_obj_t *lv_obj_get_child(lv_obj_t *object, int32_t index)
{
    int32_t seen = 0;

    for (size_t scan = 0U; scan < TEST_OBJECT_CAPACITY; ++scan)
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

    for (size_t scan = 0U; scan < TEST_OBJECT_CAPACITY; ++scan)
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
    if (object == NULL)
    {
        return;
    }
    for (size_t index = 0U; index < TEST_OBJECT_CAPACITY; ++index)
    {
        if (s_objects[index].live && s_objects[index].parent == object)
        {
            lv_obj_delete(&s_objects[index]);
        }
    }
    object->live = false;
}

void *lv_obj_add_event_cb(lv_obj_t *object, lv_event_cb_t callback,
                          lv_event_code_t code, void *user_data)
{
    (void)callback;
    (void)code;
    (void)user_data;
    assert(object != NULL);
    return NULL;
}

lv_obj_t *lv_event_get_target(lv_event_t *event)
{
    return event->target;
}

lv_obj_t *lv_event_get_current_target(lv_event_t *event)
{
    return event->target;
}

lv_result_t lv_obj_send_event(lv_obj_t *object, lv_event_code_t code,
                              void *param)
{
    (void)object;
    (void)code;
    (void)param;
    return LV_RESULT_OK;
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

lv_event_code_t lv_event_get_code(lv_event_t *event)
{
    return event->code;
}

void lv_label_set_text(lv_obj_t *label, const char *text)
{
    assert(label != NULL);
    (void)snprintf(label->text, sizeof(label->text), "%s", text);
}

const char *lv_label_get_text(const lv_obj_t *label)
{
    assert(label != NULL);
    return label->text;
}

void lv_obj_set_style_text_font(lv_obj_t *object, const lv_font_t *font,
                                int selector)
{
    (void)selector;
    assert(object != NULL);
    object->font = font;
    object->explicit_font = true;
}

void lv_obj_set_user_data(lv_obj_t *object, void *user_data)
{
    object->user_data = user_data;
}

void *lv_obj_get_user_data(lv_obj_t *object)
{
    return object->user_data;
}

lv_obj_t *lv_obj_get_parent(const lv_obj_t *object)
{
    return object->parent;
}

void app_manager_this_page_bind_back(lv_obj_t *button)
{
    lv_obj_set_hidden(button, true);
}

lv_obj_t *app_manager_this_page_screen(void)
{
    return &s_screen;
}

static void _test_reset_queue(void)
{
    memset(s_commands, 0, sizeof(s_commands));
    s_command_count = 0;
    s_reject_next = false;
    s_last_operation = APP_MANAGER_NAV_OP_RUN;
    memset(s_last_app_id, 0, sizeof(s_last_app_id));
    memset(s_last_page_id, 0, sizeof(s_last_page_id));
    s_execute_count = 0;
    s_completion_count = 0;
    s_completion_result = ESP_OK;
}

static void _test_drain_queue(void)
{
    size_t index = 0;
    while (index < s_command_count)
    {
        test_command_t command = s_commands[index++];
        s_last_operation = command.request.operation;
        (void)snprintf(s_last_app_id, sizeof(s_last_app_id), "%s",
                       command.request.app_id != NULL ?
                       command.request.app_id : "");
        (void)snprintf(s_last_page_id, sizeof(s_last_page_id), "%s",
                       command.request.page_id != NULL ?
                       command.request.page_id : "");
        ++s_execute_count;
        assert(command.completion != NULL);
        command.completion(s_completion_result,
                           command.completion_context);
        ++s_completion_count;
    }
    s_command_count = 0;
}

static void _test_expect_run(const char *expected_id)
{
    assert(s_last_operation == APP_MANAGER_NAV_OP_RUN);
    assert(strcmp(s_last_app_id, expected_id) == 0);
    assert(s_last_page_id[0] == '\0');
    assert(s_execute_count > 0U);
}

esp_err_t app_manager_navigate_async(
    const app_manager_nav_request_t *request,
    app_manager_nav_completion_cb_t completion, void *context)
{
    assert(request != NULL);
    assert(!request->has_arguments);
    assert(request->transition.effect == APP_MANAGER_TRANSITION_DEFAULT);
    assert(request->transition.duration_ms == 0U);
    assert(request->transition.reserved == 0U);
    if (s_reject_next)
    {
        s_reject_next = false;
        return ESP_ERR_NO_MEM;
    }
    if (s_command_count == TEST_QUEUE_CAPACITY)
    {
        return ESP_ERR_NO_MEM;
    }
    test_command_t *command = &s_commands[s_command_count++];
    memset(command, 0, sizeof(*command));
    command->request = *request;
    command->completion = completion;
    command->completion_context = context;
    if (request->app_id != NULL)
    {
        (void)snprintf(command->app_id, sizeof(command->app_id), "%s",
                       request->app_id);
        command->request.app_id = command->app_id;
    }
    if (request->page_id != NULL)
    {
        (void)snprintf(command->page_id, sizeof(command->page_id), "%s",
                       request->page_id);
        command->request.page_id = command->page_id;
    }
    return ESP_OK;
}

const lv_font_t *app_manager_get_font(app_theme_font_id_t id)
{
    (void)id;
    return LV_FONT_DEFAULT;
}

int main(void)
{
    memset(&s_screen, 0, sizeof(s_screen));
    s_screen.live = true;
    memset(s_objects, 0, sizeof(s_objects));
    lv_timer_t *passive_timer = app_ui_timer_create_passive(NULL, 100U, NULL);
    assert(passive_timer != NULL);
    assert(passive_timer->paused);
    lv_timer_delete(passive_timer);
    app_ui_page_t page;
    app_ui_page_create(&page, "符号字体", true);
    assert((page.content->flags & LV_OBJ_FLAG_SCROLL_MOMENTUM) != 0U);
    assert((page.header->flags & LV_OBJ_FLAG_SCROLL_MOMENTUM) == 0U);
    assert((page.root->flags & LV_OBJ_FLAG_SCROLL_MOMENTUM) == 0U);
    lv_obj_t *custom_scroll = lv_obj_create(page.content);
    assert(custom_scroll != NULL);
    app_ui_make_passive(custom_scroll, true);
    assert((custom_scroll->flags & LV_OBJ_FLAG_SCROLL_MOMENTUM) != 0U);
    app_ui_make_passive(custom_scroll, false);
    assert((custom_scroll->flags & LV_OBJ_FLAG_SCROLL_MOMENTUM) == 0U);
    app_ui_page_set_subtitle(&page, "动态副标题");
    lv_obj_t *navigation_action =
        app_ui_add_action(page.content, NULL, "导航", NULL, NULL, NULL);
    assert(navigation_action != NULL);
    lv_obj_t *navigation_text = _test_label_object("导航")->parent;
    assert(navigation_text != NULL && navigation_text->parent == navigation_action);
    assert(navigation_action->min_height == APP_UI_ROW_HEIGHT_TALL);
    assert(navigation_text->min_height == APP_UI_ROW_HEIGHT_TALL - 20);
    assert(navigation_text->flex_main == LV_FLEX_ALIGN_CENTER);
    assert(_test_explicit_font_count(LV_SYMBOL_LEFT, LV_FONT_DEFAULT) == 1U);
    assert(_test_explicit_font_count("符号字体", LV_FONT_DEFAULT) == 1U);
    assert(_test_explicit_font_count("动态副标题", LV_FONT_DEFAULT) == 1U);
    assert(_test_explicit_font_count(LV_SYMBOL_RIGHT, LV_FONT_DEFAULT) == 1U);
    assert(_test_label_height("导航") == lv_font_get_line_height(NULL));
    (void)app_ui_add_action(page.content, LV_SYMBOL_LIST, "带图标动作",
                            "副标题", NULL, NULL);
    assert(_test_label_height("带图标动作") ==
           lv_font_get_line_height(NULL));
    assert(_test_label_height("副标题") == LV_SIZE_CONTENT);

    lv_obj_t *group = app_ui_group_create(page.content);
    assert(group != NULL);
    (void)app_ui_group_add_nav_image(group, 0U, LV_SYMBOL_LIST,
                                     "分组标题", "分组副标题", NULL, NULL);
    assert(_test_label_height("分组标题") ==
           lv_font_get_line_height(NULL));
    assert(_test_label_height("分组副标题") ==
           lv_font_get_line_height(NULL));
    lv_obj_t *destructive = app_ui_group_add_danger(group, LV_SYMBOL_TRASH,
        "格式化并恢复挂载", "会清除全部内容", NULL, NULL);
    assert(destructive != NULL && destructive->height == LV_SIZE_CONTENT);
    assert(destructive->min_height == APP_UI_ROW_HEIGHT_TALL);
    assert(_test_label_height("格式化并恢复挂载") == LV_SIZE_CONTENT);
    assert(_test_label_height("会清除全部内容") == LV_SIZE_CONTENT);
    lv_obj_t *summary = NULL;
    (void)app_ui_group_add_entry(group, "条目标题", &summary, NULL, NULL);
    assert(summary != NULL);
    assert(_test_label_height("条目标题") ==
           lv_font_get_line_height(NULL));
    lv_obj_t *value = NULL;
    lv_obj_t *value_row =
        app_ui_group_add_value(group, "名称", "值", &value);
    assert(value_row != NULL && value != NULL);
    assert(value_row->flex_main == LV_FLEX_ALIGN_CENTER);
    assert(value->parent != NULL && value->parent->parent == value_row);
    assert(value->parent->flex_cross == LV_FLEX_ALIGN_CENTER);
    assert(_test_label_height("名称") == lv_font_get_line_height(NULL));
    assert(_test_label_height("值") == lv_font_get_line_height(NULL));
    lv_obj_t *tile = app_ui_add_icon_tile(page.content, 0U, LV_SYMBOL_IMAGE,
                                          "图标", NULL, NULL);
    assert(tile != NULL);
    assert(_test_label_height("图标") == lv_font_get_line_height(NULL));

    lv_obj_t *first_action = app_ui_page_set_action(&page, 0U,
        LV_SYMBOL_REFRESH,
        NULL, NULL);
    lv_obj_t *second_action = app_ui_page_set_action(&page, 0U,
        LV_SYMBOL_CLOSE,
        NULL, NULL);
    assert(first_action != NULL && second_action != NULL);
    assert(first_action != second_action);
    assert(lv_obj_is_valid(first_action) && lv_obj_is_valid(second_action));
    app_ui_page_destroy(&page);

    _test_reset_queue();
    char dynamic_id[APP_MANAGER_ID_BYTES] = "temporary-dynamic-app";
    app_ui_request_run(dynamic_id);
    assert(s_command_count == 1U);
    (void)snprintf(dynamic_id, sizeof(dynamic_id), "%s", "mutated-app-id");
    _test_drain_queue();
    assert(s_execute_count == 1U);
    assert(s_completion_count == 1U);
    _test_expect_run("temporary-dynamic-app");

    _test_reset_queue();
    for (unsigned index = 0; index < TEST_QUEUE_CAPACITY; ++index)
    {
        char id[APP_MANAGER_ID_BYTES];
        (void)snprintf(id, sizeof(id), "queued-%u", index);
        app_ui_request_run(id);
    }
    assert(s_command_count == TEST_QUEUE_CAPACITY);
    app_ui_request_run("overflow");
    assert(s_command_count == TEST_QUEUE_CAPACITY);
    _test_drain_queue();
    assert(s_execute_count == TEST_QUEUE_CAPACITY);
    assert(s_completion_count == TEST_QUEUE_CAPACITY);

    _test_reset_queue();
    s_reject_next = true;
    app_ui_request_run("rejected");
    assert(s_command_count == 0U);
    app_ui_request_run("retry");
    assert(s_command_count == 1U);
    _test_drain_queue();
    assert(s_execute_count == 1U);
    assert(s_completion_count == 1U);
    _test_expect_run("retry");

    _test_reset_queue();
    app_ui_request_back();
    assert(s_command_count == 1U);
    _test_drain_queue();
    assert(s_last_operation == APP_MANAGER_NAV_OP_BACK);
    assert(s_last_app_id[0] == '\0');
    assert(s_last_page_id[0] == '\0');
    assert(s_completion_count == 1U);

    _test_reset_queue();
    char page_app[APP_MANAGER_ID_BYTES] = "settings";
    char page_id[APP_MANAGER_ID_BYTES] = "power";
    app_ui_request_open_page(page_app, page_id);
    assert(s_command_count == 1U);
    (void)snprintf(page_app, sizeof(page_app), "%s", "mutated-app");
    (void)snprintf(page_id, sizeof(page_id), "%s", "mutated-page");
    _test_drain_queue();
    assert(s_last_operation == APP_MANAGER_NAV_OP_OPEN_PAGE);
    assert(strcmp(s_last_app_id, "settings") == 0);
    assert(strcmp(s_last_page_id, "power") == 0);
    assert(s_completion_count == 1U);

    _test_reset_queue();
    s_completion_result = ESP_FAIL;
    app_ui_request_run("completion-failure");
    _test_drain_queue();
    assert(s_completion_count == 1U);

    _test_reset_queue();
    app_ui_request_run("");
    app_ui_request_run(NULL);
    char too_long[APP_MANAGER_ID_BYTES + 1U];
    memset(too_long, 'x', sizeof(too_long));
    too_long[sizeof(too_long) - 1U] = '\0';
    app_ui_request_run(too_long);
    app_ui_request_open_page("settings", "");
    app_ui_request_open_page(NULL, "power");
    assert(s_command_count == 0U);

    puts("app_ui navigation queue tests passed");
    return 0;
}
