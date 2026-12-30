#define DBG_TAG "compass_app"
#include "mt_log.h"

#include "compass_app_persistence.h"
#include "compass_dial.h"
#include "compass_service.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_manager_ids.h"
#include "app_ui.h"
#include "chore_service.h"
#include "esp_timer.h"
#include "power_service.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#define COMPASS_PERIOD_MS 40U
#define COMPASS_SWEEP_MS 60000U
#define COMPASS_STARTUP_US 700000LL
#define COMPASS_SLOW_HINT_US 800000LL
#define COMPASS_OVERFLOW_HINT_US 400000LL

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
    const char *timeout_reason;
    compass_reader_t reader;
    int64_t started_us;
    int64_t deadline_us;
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
        if (job->save)
        {
            LOG_I("calibration saved mag1=%.2f mag2=%.2f", job->profile.sensor[0].strength_ut,
                  job->profile.sensor[1].strength_ut);
        }
        page->profile = job->profile;
        page->loaded = true;
        page->reader = (compass_reader_t)
        {
            0
        };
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
        page->reader = (compass_reader_t)
        {
            0
        };
        app_manager_pm_hold_display(0U);
    }
}

static const char *_compass_issue(const compass_progress_t *progress)
{
    const compass_fit_status_t a = progress->sensor[0].status;
    const compass_fit_status_t b = progress->sensor[1].status;
    if (a == COMPASS_FIT_COLLECTING || b == COMPASS_FIT_COLLECTING)
    {
        return NULL;
    }
    if (a == COMPASS_FIT_OK && b == COMPASS_FIT_OK)
    {
        return progress->pairs < COMPASS_MIN_PAIRS ? "同步样本不足" : "两组读数不一致";
    }
    if (progress->failures)
    {
        return a == COMPASS_FIT_OK ? "磁力计 2 异常" : "磁力计 1 异常";
    }
    if (a == COMPASS_FIT_FIELD || b == COMPASS_FIT_FIELD)
    {
        return "磁场不稳定";
    }
    if (a == COMPASS_FIT_GEOMETRY || b == COMPASS_FIT_GEOMETRY)
    {
        return "转动范围不足";
    }
    return "方向不明确";
}

static void _compass_report(const compass_page_t *page)
{
    const compass_progress_t *progress = compass_sweep_progress(page->sweep);
    static const char *const names[] = {"collecting", "missing", "geometry", "field", "orientation", "ok"};
    for (unsigned i = 0; i < 2; ++i)
    {
        const compass_fit_t *fit = &progress->sensor[i];
        const unsigned *n = fit->per_face;
        LOG_I("mag%u %s n=%u xyz=%u/%u %u/%u %u/%u radius_sd=%.2f rot=%u vertical_sd=%.2f",
              i + 1, names[fit->status], fit->samples, n[0], n[1], n[2], n[3], n[4], n[5],
              fit->radius_sd_ut, fit->orientation, fit->vertical_sd_ut);
        (void)n;
    }
    (void)names;
    LOG_I("faces=%02x pairs=%u rms=%.2f failures=%u overflow_samples=%u",
          compass_sweep_faces(page->sweep), progress->pairs, progress->pair_rms_ut,
          progress->failures, (unsigned)page->reader.overflow_samples);
}

static void _compass_guidance(compass_page_t *page)
{
    static const char *const instructions[] =
    {
        "屏幕朝上放平", "右边朝上", "顶边朝上", "左边朝上", "底边朝上", "屏幕朝下放平"
    };
    static const unsigned order[] = {4U, 0U, 2U, 1U, 3U, 5U};
    const compass_progress_t *progress = compass_sweep_progress(page->sweep);
    const unsigned faces = compass_sweep_faces(page->sweep);
    const bool fast = page->reader.last_fast_us &&
                      esp_timer_get_time() - page->reader.last_fast_us < COMPASS_SLOW_HINT_US;
    const bool overflow = page->reader.overflow_since_us &&
                          page->reader.sampled_at_us - page->reader.overflow_since_us >= COMPASS_OVERFLOW_HINT_US;
    const char *issue = _compass_issue(progress);
    if (issue)
    {
        const char *action = progress->failures ? "缓慢翻转复核" : "换个方向翻转";
        compass_dial_prompt(&page->dial, fast ? "请放慢动作" : action, issue, NULL, "取消", -1);
        return;
    }

    /* Finish one full set first. A missing face on an overloaded sensor
     * must not hold the instructions on that face for the entire sweep. */
    const compass_fit_t *fit = &progress->sensor[0];
    const compass_fit_t *peer = &progress->sensor[1];
    if (fit->status != COMPASS_FIT_COLLECTING ||
            (peer->status == COMPASS_FIT_COLLECTING && peer->samples > fit->samples))
    {
        fit = peer;
    }
    const unsigned target = COMPASS_MIN_SAMPLES / COMPASS_FACE_COUNT;
    const char *next = NULL;
    unsigned collected = 0;
    for (unsigned i = 0; i < COMPASS_FACE_COUNT; ++i)
    {
        const unsigned k = order[i];
        const unsigned n = (faces & (1U << k)) ? fit->per_face[k] : 0U;
        collected += n < target ? n : target;
        if (!next && (n == 0U || (fit->samples < COMPASS_MIN_SAMPLES && n < target)))
        {
            next = instructions[i];
        }
    }
    char text[40];
    if (page->reader.fallback_deadline_us)
    {
        (void)snprintf(text, sizeof(text), "补采磁力计 %u", fit == &progress->sensor[0] ? 1U : 2U);
    }
    else if (overflow)
    {
        (void)snprintf(text, sizeof(text), "磁场超出量程");
    }
    else if (fit->samples < COMPASS_MIN_SAMPLES)
    {
        (void)snprintf(text, sizeof(text), "有效样本 %u / %u", fit->samples, COMPASS_MIN_SAMPLES);
    }
    else
    {
        (void)snprintf(text, sizeof(text), "请补采这个面");
    }
    compass_dial_prompt(&page->dial, fast ? "请放慢动作" : next, text,
                        NULL, "取消", (int)(collected * 360U / COMPASS_MIN_SAMPLES));
}

static void _compass_present(compass_page_t *page)
{
    compass_dial_t *dial = &page->dial;
    const compass_fix_t *fix = &page->reader.fix;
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

static void _compass_save(compass_page_t *page)
{
    _compass_report(page);
    _compass_end_sweep(page);
    _compass_submit(page, true);
}

static void _compass_render(compass_page_t *page)
{
    _compass_collect(page);
    if (page->sweep && esp_timer_get_time() >= page->deadline_us)
    {
        if (compass_sweep_fallback(page->sweep, &page->pending))
        {
            _compass_save(page);
        }
        else
        {
            _compass_report(page);
            page->timeout_reason = _compass_issue(compass_sweep_progress(page->sweep));
            if (!page->timeout_reason && !(compass_sweep_faces(page->sweep) & (1U << 5)))
            {
                page->timeout_reason = "还需屏幕朝下放平";
            }
            _compass_end_sweep(page);
            page->notice = COMPASS_NOTICE_TIMEOUT;
        }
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
        compass_dial_prompt(dial, "校准未完成", page->timeout_reason ? page->timeout_reason : "有效样本不足",
                            "重新校准", "取消", -1);
        return;
    case COMPASS_NOTICE_NONE:
        break;
    }
    const char *cancel = page->sweep ? "取消" : NULL;
    const unsigned faces = page->sweep ? compass_sweep_faces(page->sweep) : 0;
    const compass_reading_status_t status = page->sampling ?
                                            compass_service_poll(&page->reader, &page->profile, page->sweep, &page->pending) :
                                            COMPASS_READING_UNAVAILABLE;
    if (page->sweep && faces != compass_sweep_faces(page->sweep))
    {
        LOG_I("faces=%02x overflow_mask=%u", compass_sweep_faces(page->sweep), page->reader.overflow_mask);
    }
    switch (status)
    {
    case COMPASS_READING_READY:
        _compass_present(page);
        break;
    case COMPASS_READING_UNAVAILABLE:
        compass_dial_prompt(dial, "磁力计不可用", "请检查设备", NULL, cancel, -1);
        break;
    case COMPASS_READING_NO_FIELD:
    {
        const bool starting = esp_timer_get_time() - page->started_us < COMPASS_STARTUP_US;
        compass_dial_prompt(dial, starting ? "正在感应" : "磁力计不可用",
                            starting ? "请稍候" : "等待传感器恢复", NULL, cancel, -1);
        break;
    }
    case COMPASS_READING_NO_ATTITUDE:
        compass_dial_prompt(dial, "姿态不可用", "等待加速度计恢复", NULL, cancel, -1);
        break;
    case COMPASS_READING_STALE:
        compass_dial_prompt(dial, "读数已过期", "等待新数据", NULL, cancel, -1);
        break;
    case COMPASS_READING_CALIBRATING:
        _compass_guidance(page);
        break;
    case COMPASS_READING_CALIBRATED:
        _compass_save(page);
        compass_dial_prompt(dial, "正在保存", "请稍候", NULL, NULL, -1);
        break;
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
            page->reader = (compass_reader_t)
            {
                0
            };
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
    page->reader = (compass_reader_t)
    {
        0
    };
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
