#define DBG_TAG "level_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "chore_service.h"
#include "imu_service.h"
#include "level_app_persistence.h"
#include "level_math.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>

#define LEVEL_BOARD_SIZE 268
#define LEVEL_BUBBLE_SIZE 32
#define LEVEL_CENTER (LEVEL_BOARD_SIZE / 2)
#define LEVEL_INK 0xE6FFFB
#define LEVEL_GRID 0x387478
#define LEVEL_CYAN 0x59EBD6
#define LEVEL_BALANCED 0x98FFDF
#define LEVEL_MAX_DEGREES 15.0F
#define LEVEL_LEVEL_DEGREES 1.5F
#define LEVEL_REFRESH_MS 16U
#define LEVEL_READOUT_MS 50U

static const level_math_config_t s_level_math_config =
{
    /* Preserve the smoothing time of 0.2 per 50 ms at the faster cadence. */
    .filter_alpha = 0.069F,
    .max_degrees = LEVEL_MAX_DEGREES,
    .level_degrees = LEVEL_LEVEL_DEGREES,
    .board_size = LEVEL_BOARD_SIZE,
    .bubble_size = LEVEL_BUBBLE_SIZE,
};

typedef struct level_page_state
{
    lv_obj_t *root;
    lv_obj_t *roll;
    lv_obj_t *pitch;
    lv_obj_t *state_label;
    lv_obj_t *info_label;
    lv_obj_t *bubble;
    lv_obj_t *target;
    lv_timer_t *refresh_timer;
    uint32_t last_readout_ms;
    int32_t last_bubble_x;
    int32_t last_bubble_y;
    uint32_t last_bubble_color;
    bool last_bubble_visible;
    char last_state[24];
    uint32_t last_state_color;
    float roll_offset;
    float pitch_offset;
    level_math_filter_t filter;
    uint32_t job_generation;
    bool calibration_op_save;
    bool calibration_error;
} level_page_state_t;

_Static_assert(sizeof(level_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Level page state exceeds lifecycle arena slot");

/* Calibration jobs must never touch the page arena: the page can be
 * unmapped and stopped while a job runs. Results land in this app-scope
 * generation mailbox (single-instance app, submits from the UI worker only)
 * and are consumed by the refresh timer on the next tick with the matching
 * generation, so a stale job can never overwrite a newer attempt. */
static uint32_t s_submit_sequence;
static atomic_uint s_done_generation;
static atomic_int s_done_result;
static float s_done_roll;
static float s_done_pitch;
static atomic_uint s_latest_generation; /* only the newest job may publish */

static void _level_set_status(level_page_state_t *state, const char *text,
                              app_ui_status_t status, uint32_t accent)
{
    if (strcmp(state->last_state, text) == 0 &&
            state->last_state_color == (uint32_t)status)
    {
        return;
    }
    (void)snprintf(state->last_state, sizeof(state->last_state), "%s", text);
    state->last_state_color = (uint32_t)status;
    app_ui_set_status_text(state->state_label, text, status);
    if (accent != 0U)
    {
        lv_obj_set_style_text_color(state->state_label,
                                    lv_color_hex(accent), 0);
    }
}

static void _level_render(level_page_state_t *state)
{
    imu_service_snapshot_t snapshot;
    if (imu_service_get_snapshot(&snapshot) != ESP_OK || !snapshot.valid)
    {
        state->filter.valid = false;
        _level_set_status(state, "传感器不可用", APP_UI_STATUS_ERROR, 0U);
        app_ui_label_set_text_if(state->roll, "左右 --");
        app_ui_label_set_text_if(state->pitch, "前后 --");
        app_ui_label_set_text_if(state->info_label, "温度 -- °C");
        if (state->last_bubble_visible)
        {
            state->last_bubble_visible = false;
            lv_obj_set_hidden(state->bubble, true);
        }
        return;
    }
    const imu_service_vector_t *acc = &snapshot.sample.acceleration_mps2;
    const level_math_vector_t vector =
    {
        .x = acc->x,
        .y = acc->y,
        .z = acc->z,
    };
    const bool first_sample = !state->filter.valid;
    const level_math_result_t result = level_math_compute(&vector,
        &s_level_math_config, &state->filter,
        state->roll_offset,
        state->pitch_offset);
    /* Keep the moving bubble independent of text formatting and layout.
     * Carry the remainder so 16 ms ticks do not turn a 50 ms period into 64 ms. */
    const uint32_t now = lv_tick_get();
    const uint32_t elapsed = now - state->last_readout_ms;
    if (first_sample || elapsed >= LEVEL_READOUT_MS)
    {
        state->last_readout_ms = first_sample ? now : now - elapsed % LEVEL_READOUT_MS;
        char text[24];
        (void)snprintf(text, sizeof(text), "左右 %+.1f°", result.roll_deg);
        app_ui_label_set_text_if(state->roll, text);
        (void)snprintf(text, sizeof(text), "前后 %+.1f°", result.pitch_deg);
        app_ui_label_set_text_if(state->pitch, text);
        char info[64];
        (void)snprintf(info, sizeof(info), "温度 %.1f °C",
                       snapshot.sample.temperature_c);
        app_ui_label_set_text_if(state->info_label, info);
    }

    const float magnitude = result.magnitude_deg;
    const bool level = result.level;
    if (state->job_generation != 0U)
    {
        _level_set_status(state, state->calibration_op_save ? "正在保存校准" :
                          "读取校准", APP_UI_STATUS_ACCENT, 0U);
    }
    else if (state->calibration_error)
    {
        _level_set_status(state, "校准保存失败", APP_UI_STATUS_ERROR, 0U);
    }
    else if (level)
    {
        _level_set_status(state, "已水平", APP_UI_STATUS_NEUTRAL, LEVEL_BALANCED);
    }
    else if (magnitude < 5.0F)
    {
        _level_set_status(state, "轻微倾斜", APP_UI_STATUS_WARNING, 0U);
    }
    else
    {
        _level_set_status(state, "明显倾斜", APP_UI_STATUS_ERROR, 0U);
    }

    const int32_t x = result.bubble_x;
    const int32_t y = result.bubble_y;
    const uint32_t color = level ? LEVEL_BALANCED : LEVEL_CYAN;
    if (!state->last_bubble_visible)
    {
        state->last_bubble_visible = true;
        lv_obj_set_hidden(state->bubble, false);
    }
    if (x != state->last_bubble_x || y != state->last_bubble_y)
    {
        state->last_bubble_x = x;
        state->last_bubble_y = y;
        lv_obj_set_pos(state->bubble, x, y);
    }
    if (color != state->last_bubble_color)
    {
        state->last_bubble_color = color;
        lv_obj_set_style_bg_color(state->bubble, lv_color_hex(color), 0);
        lv_obj_set_style_border_color(state->target, lv_color_hex(
                                          level ? LEVEL_BALANCED : LEVEL_CYAN),
                                      0);
    }
}

typedef enum
{
    LEVEL_CALIBRATION_LOAD = 0,
    LEVEL_CALIBRATION_SAVE,
} level_calibration_operation_t;

typedef struct level_calibration_job
{
    level_calibration_operation_t operation;
    float roll_offset;
    float pitch_offset;
    uint32_t generation;
} level_calibration_job_t;

static void _level_calibration_job(const chore_service_cancel_token_t *cancel,
                                   void *argument)
{
    level_calibration_job_t *job = argument;
    if (job == NULL || chore_service_cancel_pending(cancel))
    {
        return;
    }
    if (atomic_load_explicit(&s_latest_generation, memory_order_acquire) !=
            job->generation)
    {
        return; /* a newer attempt exists; publishing would clobber it */
    }
    float roll = job->roll_offset;
    float pitch = job->pitch_offset;
    esp_err_t result = ESP_FAIL;
    if (job->operation == LEVEL_CALIBRATION_LOAD)
    {
        result = level_app_persistence_load(&roll, &pitch);
    }
    else
    {
        result = level_app_persistence_save(job->roll_offset,
                                            job->pitch_offset);
    }
    if (chore_service_cancel_pending(cancel))
    {
        return;
    }
    atomic_store_explicit(&s_done_result, (int)result, memory_order_relaxed);
    s_done_roll = roll;
    s_done_pitch = pitch;
    atomic_store_explicit(&s_done_generation, job->generation,
                          memory_order_release);
}

static void _level_calibration_release(void *argument)
{
    free(argument);
}

static void _level_calibration_apply_result(level_page_state_t *state)
{
    const uint32_t generation = state->job_generation;
    if (generation == 0U ||
            atomic_load_explicit(&s_done_generation,
                                 memory_order_acquire) != generation)
    {
        return;
    }
    state->job_generation = 0U;
    const esp_err_t result = (esp_err_t)atomic_load_explicit(&s_done_result,
        memory_order_relaxed);
    if (result != ESP_OK)
    {
        if (!state->calibration_op_save)
        {
            return;
        }
        state->calibration_error = true;
        _level_set_status(state, "校准保存失败", APP_UI_STATUS_ERROR, 0U);
        return;
    }
    state->roll_offset = s_done_roll;
    state->pitch_offset = s_done_pitch;
    state->calibration_error = false;
    state->filter.valid = false;
}

static esp_err_t _level_submit_calibration(level_page_state_t *state,
        level_calibration_operation_t operation,
        float roll_offset,
        float pitch_offset)
{
    level_calibration_job_t *job = calloc(1U, sizeof(*job));
    if (job == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    job->operation = operation;
    job->generation = ++s_submit_sequence;
    state->job_generation = job->generation;
    state->calibration_op_save = operation == LEVEL_CALIBRATION_SAVE;
    job->roll_offset = roll_offset;
    job->pitch_offset = pitch_offset;
    const chore_service_job_t chore =
    {
        .run = _level_calibration_job,
        .release = _level_calibration_release,
        .arg = job,
    };
    chore_service_handle_t handle;
    atomic_store_explicit(&s_latest_generation, job->generation,
                          memory_order_release);
    if (chore_service_submit(&chore, &handle) != ESP_OK)
    {
        state->job_generation = 0U;
        free(job);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void _level_refresh(lv_timer_t *timer)
{
    level_page_state_t *state = lv_timer_get_user_data(timer);
    _level_calibration_apply_result(state);
    _level_render(state);
}

static void _level_calibrate(lv_event_t *event)
{
    level_page_state_t *state = lv_event_get_user_data(event);
    imu_service_snapshot_t snapshot;
    if (lv_event_get_code(event) != LV_EVENT_CLICKED ||
            imu_service_get_snapshot(&snapshot) != ESP_OK || !snapshot.valid)
    {
        return;
    }
    const imu_service_vector_t *acc = &snapshot.sample.acceleration_mps2;
    if (state->job_generation != 0U)
    {
        return;
    }
    const level_math_vector_t vector =
    {
        .x = acc->x,
        .y = acc->y,
        .z = acc->z,
    };
    float roll_offset = 0.0F;
    float pitch_offset = 0.0F;
    level_math_raw_angles(&vector, &roll_offset, &pitch_offset);
    const esp_err_t result = _level_submit_calibration(state,
        LEVEL_CALIBRATION_SAVE,
        roll_offset,
        pitch_offset);
    _level_set_status(state,
                      result == ESP_OK ? "正在保存校准" : "校准提交失败",
                      result == ESP_OK ? APP_UI_STATUS_ACCENT :
                      APP_UI_STATUS_ERROR, 0U);
}

static lv_obj_t *_level_label(lv_obj_t *parent, const char *text,
                              app_theme_font_id_t font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, app_ui_font(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    app_ui_make_passive(label, false);
    return label;
}

static lv_obj_t *_level_circle(lv_obj_t *board, int32_t size, uint32_t color, int32_t stroke)
{
    lv_obj_t *circle = lv_obj_create(board);
    lv_obj_remove_style_all(circle);
    lv_obj_set_size(circle, size, size);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(circle, stroke, 0);
    lv_obj_set_style_border_color(circle, lv_color_hex(color), 0);
    app_ui_make_passive(circle, false);
    lv_obj_center(circle);
    return circle;
}

static void _level_build_dial(level_page_state_t *state, int32_t top)
{
    lv_obj_t *board = lv_obj_create(state->root);
    lv_obj_remove_style_all(board);
    lv_obj_set_size(board, LEVEL_BOARD_SIZE, LEVEL_BOARD_SIZE);
    lv_obj_align(board, LV_ALIGN_TOP_MID, 0, top);
    lv_obj_set_style_radius(board, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(board, lv_color_hex(0x0B2E35), 0);
    lv_obj_set_style_bg_opa(board, LV_OPA_COVER, 0);
    app_ui_make_passive(board, false);

    /* The bubble centre moves 114 px at 15 degrees. Mark 5 and 10 degrees. */
    _level_circle(board, LEVEL_BOARD_SIZE, LEVEL_CYAN, 2);
    _level_circle(board, 152, LEVEL_GRID, 1);
    _level_circle(board, 76, LEVEL_GRID, 1);
    static const lv_point_precise_t axes[][2] =
    {
        {{4, LEVEL_CENTER}, {LEVEL_BOARD_SIZE - 4, LEVEL_CENTER}},
        {{LEVEL_CENTER, 4}, {LEVEL_CENTER, LEVEL_BOARD_SIZE - 4}},
    };
    for (size_t axis = 0; axis < 2; ++axis)
    {
        lv_obj_t *line = lv_line_create(board);
        lv_line_set_points(line, axes[axis], 2);
        lv_obj_set_style_line_width(line, 1, 0);
        lv_obj_set_style_line_color(line, lv_color_hex(LEVEL_GRID), 0);
        app_ui_make_passive(line, false);
    }
    /* Direction scale: 36 marks at 10-degree steps, inset 5 px from the rim. */
    lv_obj_t *ticks = app_ui_round_ticks_create(board, 36, 3);
    lv_obj_set_style_pad_all(ticks, 5, 0);
    lv_obj_set_style_length(ticks, 5, LV_PART_ITEMS);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_ITEMS);
    lv_obj_set_style_line_color(ticks, lv_color_hex(LEVEL_GRID), LV_PART_ITEMS);
    lv_obj_set_style_length(ticks, 9, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(ticks, 2, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(ticks, lv_color_hex(LEVEL_CYAN), LV_PART_INDICATOR);

    state->target = _level_circle(board, 56, LEVEL_CYAN, 2);
    state->bubble = _level_circle(board, LEVEL_BUBBLE_SIZE, LEVEL_INK, 2);
    lv_obj_set_hidden(state->bubble, true);
    lv_obj_set_align(state->bubble, LV_ALIGN_TOP_LEFT);
    lv_obj_set_style_bg_opa(state->bubble, LV_OPA_COVER, 0);
    lv_obj_t *shine = _level_circle(state->bubble, 7, LEVEL_INK, 0);
    lv_obj_set_style_bg_color(shine, lv_color_hex(LEVEL_INK), 0);
    lv_obj_set_style_bg_opa(shine, LV_OPA_COVER, 0);
    lv_obj_align(shine, LV_ALIGN_CENTER, -5, -6);
}

static void _level_mount(const app_manager_page_context_t *context)
{
    level_page_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    lv_obj_t *root = app_ui_root_create(context->screen, 0x041A20);
    state->root = root;
    lv_obj_align(app_ui_back_create(root, LEVEL_INK), LV_ALIGN_TOP_LEFT,
                 app_ui_safe_edge(APP_UI_SAFE_LEFT, 12),
                 app_ui_safe_edge(APP_UI_SAFE_TOP, 4));
    state->info_label = _level_label(root, "温度 -- °C", APP_THEME_FONT_SMALL, 0xA3CBC8);
    const int32_t info_top = app_ui_safe_edge(APP_UI_SAFE_TOP, 6);
    const int32_t dial_top = info_top + lv_font_get_line_height(app_ui_font(APP_THEME_FONT_SMALL)) + 6;
    lv_obj_align(state->info_label, LV_ALIGN_TOP_MID, 0, info_top);
    _level_build_dial(state, dial_top);

    if (_level_submit_calibration(state, LEVEL_CALIBRATION_LOAD, 0.0F,
                                  0.0F) != ESP_OK)
    {
        LOG_W("calibration load unavailable");
    }

    state->roll = _level_label(root, "左右 --", APP_THEME_FONT_BODY, LEVEL_INK);
    state->pitch = _level_label(root, "前后 --", APP_THEME_FONT_BODY, LEVEL_INK);
    const int32_t reading_top = dial_top + LEVEL_BOARD_SIZE + 9;
    lv_obj_align(state->roll, LV_ALIGN_TOP_MID, -86, reading_top);
    lv_obj_align(state->pitch, LV_ALIGN_TOP_MID, 86, reading_top);
    state->state_label = _level_label(root, "读取中", APP_THEME_FONT_SMALL, LEVEL_CYAN);
    lv_obj_align(state->state_label, LV_ALIGN_TOP_MID, 0,
                 reading_top + lv_font_get_line_height(app_ui_font(APP_THEME_FONT_BODY)) + 6);

    lv_obj_t *calibrate = app_ui_button_target_create(root, 260, 52, _level_calibrate, state);
    lv_obj_align(calibrate, LV_ALIGN_BOTTOM_MID, 0,
                 -app_ui_safe_edge(APP_UI_SAFE_BOTTOM, 14));
    lv_obj_set_style_radius(calibrate, 10, 0);
    lv_obj_set_style_bg_opa(calibrate, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(calibrate, lv_color_hex(0x144449), 0);
    lv_obj_set_style_bg_color(calibrate, lv_color_hex(0x226162), LV_STATE_PRESSED);
    lv_obj_center(_level_label(calibrate, "校准当前位置", APP_THEME_FONT_BODY, LEVEL_INK));

    state->refresh_timer = app_ui_timer_create_passive(_level_refresh, LEVEL_REFRESH_MS, state);
    _level_render(state);
}

static esp_err_t _level_pause(const app_manager_page_context_t *context)
{
    app_manager_pm_hold_display(0U);
    level_page_state_t *state = context->state;
    state->filter.valid = false;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    return ESP_OK;
}

static void _level_resume(const app_manager_page_context_t *context)
{
    app_manager_pm_hold_display(APP_MANAGER_PM_HOLD_UNTIL_RELEASE);
    level_page_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _level_render(state);
}

static void _level_unmount(const app_manager_page_context_t *context)
{
    level_page_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    /* No job cancel here: the bounded chore only writes the app-scope
     * generation mailbox, never this arena. A result that arrives after
     * unmount is consumed (or superseded) by the next mount's load. */
    lv_obj_delete(state->root);
    state->root = NULL;
    state->roll = NULL;
    state->pitch = NULL;
    state->state_label = NULL;
    state->info_label = NULL;
    state->bubble = NULL;
    state->target = NULL;
}

static const app_manager_page_ops_t s_level_ops =
{
    .mount = _level_mount,
    .resume = _level_resume,
    .pause = _level_pause,
    .unmount = _level_unmount,
};

static const app_manager_page_definition_t s_level_definition =
{
    .ops = &s_level_ops,
    .memory_size = sizeof(level_page_state_t),
};

static const app_manager_page_route_t s_level_routes[] =
{
    {.page_id = "root", .definition = &s_level_definition, .user_data = NULL},
};

APP_MANAGER_APP_EXPORT_META(level, APP_IMAGE_LEVEL_ICON, "水平仪",
                            APP_MANAGER_ID_LEVEL, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_level_routes, 40U,
                            "倾角与校准");
