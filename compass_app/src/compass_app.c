#include "compass_app_persistence.h"
#include "compass_dial.h"
#include "compass_math.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_manager_ids.h"
#include "app_ui.h"
#include "chore_service.h"
#include "esp_timer.h"
#include "imu_service.h"
#include "power_service.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#define COMPASS_PERIOD_MS 40U
#define COMPASS_SWEEP_MS 60000U
#define COMPASS_FIELD_MAX_AGE_US 400000LL
#define COMPASS_ACCEL_MAX_AGE_US 150000LL
#define COMPASS_STARTUP_US 700000LL
#define COMPASS_SWEEP_MAX_DPS 125.0F
#define COMPASS_SLOW_HINT_US 800000LL
#define COMPASS_SETTLE_US 100000LL

typedef enum
{
    COMPASS_NOTICE_NONE,
    COMPASS_NOTICE_LOAD,
    COMPASS_NOTICE_SAVE,
    COMPASS_NOTICE_MEMORY,
    COMPASS_NOTICE_TIMEOUT,
} compass_notice_t;

/* The page and worker each hold one reference. A late release never needs a
 * page pointer, even when STOP has already returned the arena slot. */
typedef struct compass_job
{
    atomic_uint references;
    bool save;
    esp_err_t result;
    compass_profile_t profile;
} compass_job_t;

typedef struct compass_page
{
    compass_dial_t dial;
    lv_timer_t *timer;
    compass_job_t *job;
    compass_profile_t profile;
    compass_profile_t pending;
    compass_sweep_t *sweep;
    compass_notice_t notice;
    int64_t last_field_us;
    int64_t started_us;
    int64_t deadline_us;
    int64_t last_fast_us;
    compass_fix_t fix;
    float angle;
    bool loaded;
    bool sampling;
} compass_page_t;

_Static_assert(sizeof(compass_page_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Compass page must fit the lifecycle arena");

static void _compass_run_job(const chore_service_cancel_token_t *cancel, void *arg)
{
    compass_job_t *job = arg;
    if (!chore_service_cancel_pending(cancel))
    {
        job->result = job->save ? compass_app_persistence_save(&job->profile) :
                      compass_app_persistence_load(&job->profile);
    }
}

static void _compass_release_job(void *arg)
{
    compass_job_t *job = arg;
    if (atomic_fetch_sub_explicit(&job->references, 1U, memory_order_acq_rel) == 1U)
    {
        free(job);
    }
}

static void _compass_submit(compass_page_t *page, bool save)
{
    page->notice = save ? COMPASS_NOTICE_SAVE : COMPASS_NOTICE_LOAD;
    compass_job_t *job = calloc(1, sizeof(*job));
    if (job == NULL)
    {
        return;
    }
    atomic_init(&job->references, 2U);
    job->save = save;
    job->result = ESP_FAIL;
    job->profile = page->pending;
    const chore_service_job_t chore =
    {
        .run = _compass_run_job,
        .release = _compass_release_job,
        .arg = job,
    };
    chore_service_handle_t handle;
    if (chore_service_submit(&chore, &handle) != ESP_OK)
    {
        free(job);
        return;
    }
    page->notice = COMPASS_NOTICE_NONE;
    page->job = job;
}

static void _compass_collect(compass_page_t *page)
{
    compass_job_t *job = page->job;
    if (job == NULL || atomic_load_explicit(&job->references, memory_order_acquire) != 1U)
    {
        return;
    }
    if (job->result == ESP_OK)
    {
        page->profile = job->profile;
        page->loaded = true;
        page->last_field_us = 0;
    }
    else
    {
        page->notice = job->save ? COMPASS_NOTICE_SAVE : COMPASS_NOTICE_LOAD;
    }
    page->job = NULL;
    _compass_release_job(job);
}

static void _compass_end_sweep(compass_page_t *page)
{
    if (page->sweep != NULL)
    {
        compass_sweep_destroy(page->sweep);
        page->sweep = NULL;
        page->last_field_us = 0;
        page->last_fast_us = 0;
        app_manager_pm_hold_display(0U);
    }
}

static void _compass_guidance(compass_page_t *page)
{
    static const char *const instructions[] =
    {
        "屏幕朝上", "右侧朝上", "背面朝上", "左侧朝上", "顶部朝上", "底部朝上"
    };
    static const unsigned order[] = {4U, 0U, 5U, 1U, 2U, 3U};
    const unsigned faces = compass_sweep_faces(page->sweep);
    unsigned count = 0;
    const char *next = NULL;
    for (unsigned i = 0; i < 6U; ++i)
    {
        if (faces & (1U << order[i]))
        {
            ++count;
        }
        else if (next == NULL)
        {
            next = instructions[i];
        }
    }
    char text[24];
    (void)snprintf(text, sizeof(text), "已采集 %u / 6", count);
    if (page->last_fast_us && esp_timer_get_time() - page->last_fast_us < COMPASS_SLOW_HINT_US)
    {
        next = "请放慢动作";
    }
    compass_dial_prompt(&page->dial, next ? next : "继续转动", text,
                        NULL, "取消", (int)count);
}

static bool _compass_read(compass_page_t *page, compass_sample_t *sample, int64_t *stamp)
{
    const char *cancel = page->sweep ? "取消" : NULL;
    power_service_diagnostics_t field;
    imu_service_snapshot_t imu;
    if (!page->sampling || power_service_get_diagnostics(&field) != ESP_OK)
    {
        compass_dial_prompt(&page->dial, "磁力计不可用", "请检查设备", NULL, cancel, -1);
        return false;
    }
    const bool has_imu = imu_service_get_snapshot(&imu) == ESP_OK && imu.valid;
    const int64_t now = esp_timer_get_time();
    if (field.sampled_at_us == 0 || (!field.valid[0] && !field.valid[1]))
    {
        const bool starting = now - page->started_us < COMPASS_STARTUP_US;
        compass_dial_prompt(&page->dial, starting ? "正在感应" : "磁力计不可用",
                            starting ? "请稍候" : "等待传感器恢复", NULL, cancel, -1);
        return false;
    }
    if (!has_imu || imu.sampled_at_us <= 0 || now - imu.sampled_at_us > COMPASS_ACCEL_MAX_AGE_US)
    {
        compass_dial_prompt(&page->dial, "姿态不可用", "等待加速度计恢复", NULL, cancel, -1);
        return false;
    }
    if (field.sampled_at_us > now || now - field.sampled_at_us > COMPASS_FIELD_MAX_AGE_US ||
            imu.sampled_at_us > now)
    {
        compass_dial_prompt(&page->dial, "读数已过期", "等待新数据", NULL, cancel, -1);
        return false;
    }
    if (page->sweep)
    {
        /* The field and IMU are polled asynchronously. At high angular
         * rates even a small skew corrupts the mounting rotation fit. */
        const imu_service_vector_t *w = &imu.sample.angular_velocity_dps;
        if (w->x * w->x + w->y * w->y + w->z * w->z >
                COMPASS_SWEEP_MAX_DPS * COMPASS_SWEEP_MAX_DPS)
        {
            page->last_fast_us = now;
        }
        if (imu.sampled_at_us < field.sampled_at_us ||
                (page->last_fast_us && now - page->last_fast_us < COMPASS_SETTLE_US))
        {
            _compass_guidance(page);
            return false;
        }
    }
    const imu_service_vector_t *acc = &imu.sample.acceleration_mps2;
    sample->acceleration = (compass_vector_t)
    {
        acc->x, acc->y, acc->z
    };
    for (unsigned i = 0; i < 2U; ++i)
    {
        const float *v = field.field_ut[i];
        sample->field[i] = (compass_vector_t)
        {
            v[0], v[1], v[2]
        };
        sample->valid[i] = field.valid[i];
    }
    *stamp = field.sampled_at_us;
    return true;
}

static void _compass_present(compass_page_t *page)
{
    compass_dial_t *dial = &page->dial;
    const compass_fix_t *fix = &page->fix;
    switch (fix->status)
    {
    case COMPASS_OK:
        if (dial->live)
        {
            page->angle = compass_interpolate(page->angle, fix->heading_deg, 0.42F);
        }
        else
        {
            page->angle = fix->heading_deg;
        }
        compass_dial_bearing(dial, compass_degrees(page->angle),
                             (unsigned)(fix->strength_ut + 0.5F), fix->sensors == 1U);
        break;
    case COMPASS_UNCALIBRATED:
        compass_dial_prompt(dial, "首次使用", "翻转设备，校准磁场", "开始校准", NULL, -1);
        break;
    case COMPASS_TILTED:
        compass_dial_prompt(dial, "倾角过大", "请将屏幕朝上放平", NULL, "校准", -1);
        break;
    case COMPASS_MOVING:
        compass_dial_prompt(dial, "请拿稳设备", "静止后自动恢复", NULL, "校准", -1);
        break;
    case COMPASS_DISTURBED:
        compass_dial_prompt(dial, "磁场干扰", "移开磁性物体后重试", NULL, "校准", -1);
        break;
    case COMPASS_NO_FIELD:
        compass_dial_prompt(dial, "传感器已变更", "请重新校准", "开始校准", NULL, -1);
        break;
    }
}

static void _compass_render(compass_page_t *page)
{
    _compass_collect(page);
    if (page->sweep && esp_timer_get_time() >= page->deadline_us)
    {
        _compass_end_sweep(page);
        page->notice = COMPASS_NOTICE_TIMEOUT;
    }
    compass_dial_t *dial = &page->dial;
    if (page->job)
    {
        compass_dial_prompt(dial, page->job->save ? "正在保存" : "正在读取",
                            "请稍候", NULL, NULL, -1);
        return;
    }
    switch (page->notice)
    {
    case COMPASS_NOTICE_LOAD:
        compass_dial_prompt(dial, "读取失败", "无法读取校准记录", "重试读取", NULL, -1);
        return;
    case COMPASS_NOTICE_SAVE:
        compass_dial_prompt(dial, "保存失败", "原校准未更改", "重试保存", "取消", -1);
        return;
    case COMPASS_NOTICE_MEMORY:
        compass_dial_prompt(dial, "内存不足", "请稍后再试", "重新校准", "取消", -1);
        return;
    case COMPASS_NOTICE_TIMEOUT:
        compass_dial_prompt(dial, "校准未完成", "换个位置再试", "重新校准", "取消", -1);
        return;
    case COMPASS_NOTICE_NONE:
        break;
    }
    compass_sample_t sample;
    int64_t stamp;
    if (!_compass_read(page, &sample, &stamp))
    {
        page->last_field_us = 0;
        return;
    }
    if (stamp != page->last_field_us)
    {
        page->last_field_us = stamp;
        if (page->sweep)
        {
            if (compass_sweep_add(page->sweep, &sample, &page->pending))
            {
                _compass_end_sweep(page);
                _compass_submit(page, true);
                compass_dial_prompt(dial, "正在保存", "请稍候", NULL, NULL, -1);
                return;
            }
        }
        else
        {
            page->fix = compass_measure(&sample, &page->profile);
        }
    }
    if (page->sweep)
    {
        _compass_guidance(page);
    }
    else
    {
        _compass_present(page);
    }
}

static void _compass_action(lv_event_t *event)
{
    compass_page_t *page = lv_event_get_user_data(event);
    if (page->job || !page->sampling)
    {
        return;
    }
    if (page->sweep || (page->notice != COMPASS_NOTICE_NONE &&
                        lv_event_get_current_target(event) == page->dial.action))
    {
        _compass_end_sweep(page);
        page->notice = COMPASS_NOTICE_NONE;
    }
    else if (page->notice == COMPASS_NOTICE_LOAD || page->notice == COMPASS_NOTICE_SAVE)
    {
        _compass_submit(page, page->notice == COMPASS_NOTICE_SAVE);
    }
    else
    {
        page->sweep = compass_sweep_create();
        if (page->sweep == NULL)
        {
            page->notice = COMPASS_NOTICE_MEMORY;
        }
        else
        {
            page->notice = COMPASS_NOTICE_NONE;
            page->last_field_us = 0;
            page->deadline_us = esp_timer_get_time() + COMPASS_SWEEP_MS * 1000LL;
            app_manager_pm_hold_display(COMPASS_SWEEP_MS);
        }
    }
    _compass_render(page);
}

static void _compass_tick(lv_timer_t *timer)
{
    _compass_render(lv_timer_get_user_data(timer));
}

static void _compass_mount(const app_manager_page_context_t *context)
{
    compass_page_t *page = context->state;
    compass_dial_create(&page->dial, context->screen, _compass_action, page);
    page->timer = app_ui_timer_create_passive(_compass_tick, COMPASS_PERIOD_MS, page);
    compass_dial_prompt(&page->dial, "正在感应", "请稍候", NULL, NULL, -1);
}

static void _compass_resume(const app_manager_page_context_t *context)
{
    compass_page_t *page = context->state;
    if (page->timer == NULL)
    {
        compass_dial_prompt(&page->dial, "无法启动", "请退出后重试", NULL, NULL, -1);
        return;
    }
    page->started_us = esp_timer_get_time();
    page->last_field_us = 0;
    page->sampling = power_service_magnetometer_enable(true) == ESP_OK;
    if (!page->loaded && page->job == NULL && page->sampling)
    {
        _compass_submit(page, false);
    }
    _compass_render(page);
    lv_timer_resume(page->timer);
}

static esp_err_t _compass_pause(const app_manager_page_context_t *context)
{
    compass_page_t *page = context->state;
    if (page->timer)
    {
        lv_timer_pause(page->timer);
    }
    _compass_end_sweep(page);
    if (page->sampling)
    {
        const esp_err_t result = power_service_magnetometer_enable(false);
        if (result != ESP_OK && result != ESP_ERR_NOT_SUPPORTED)
        {
            return result;
        }
        page->sampling = false;
    }
    return ESP_OK;
}

static void _compass_unmount(const app_manager_page_context_t *context)
{
    compass_page_t *page = context->state;
    if (page->timer)
    {
        lv_timer_delete(page->timer);
        page->timer = NULL;
    }
    lv_obj_delete(page->dial.root);
    page->dial = (compass_dial_t)
    {
        0
    };
}

static esp_err_t _compass_stop(const app_manager_page_context_t *context)
{
    compass_page_t *page = context->state;
    if (page->job)
    {
        _compass_release_job(page->job);
        page->job = NULL;
    }
    return ESP_OK;
}

static const app_manager_page_ops_t s_compass_ops =
{
    .mount = _compass_mount,
    .resume = _compass_resume,
    .pause = _compass_pause,
    .unmount = _compass_unmount,
    .stop = _compass_stop,
};

static const app_manager_page_definition_t s_compass_definition =
{
    .ops = &s_compass_ops,
    .memory_size = sizeof(compass_page_t),
};

static const app_manager_page_route_t s_compass_routes[] =
{
    {.page_id = "root", .definition = &s_compass_definition},
};

APP_MANAGER_APP_EXPORT_META(compass, APP_IMAGE_COMPASS_ICON, "指南针",
                            APP_MANAGER_ID_COMPASS, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_compass_routes, 41U,
                            "磁北方向与方位角");
