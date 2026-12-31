#define DBG_TAG "diagnostics_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "audio_service.h"
#include "connectivity_manager.h"
#include "device_link_service.h"
#include "imu_service.h"
#include "power_service.h"
#include "sd_storage_service.h"
#include "time_service.h"

#include <stdio.h>
#include <string.h>

typedef struct diagnostics_row
{
    lv_obj_t *dot;
    lv_obj_t *value;
} diagnostics_row_t;

typedef struct diagnostics_page_state
{
    app_ui_page_t page;
    diagnostics_row_t rows[6];
    diagnostics_row_t magnetometer_rows[2];
    diagnostics_row_t motion;
    diagnostics_row_t gestures;
    diagnostics_row_t cell;
    diagnostics_row_t modes[POWER_MODE_COUNT];
    diagnostics_row_t wakes;
    diagnostics_row_t failures;
    lv_timer_t *refresh_timer;
} diagnostics_page_state_t;

_Static_assert(sizeof(diagnostics_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Diagnostics page state exceeds lifecycle arena slot");

static const char *const s_diagnostics_names[] =
{
    "IMU", "音频", "SD", "RTC/NTP", "Wi-Fi", "蓝牙",
};

static void _diagnostics_set(diagnostics_row_t *row, uint32_t color,
                             const char *text)
{
    lv_obj_set_style_bg_color(row->dot, lv_color_hex(color), 0);
    app_ui_label_set_text_if(row->value, text);
}

static int _diagnostics_round_ut(float field)
{
    return (int)(field >= 0.0f ? field + 0.5f : field - 0.5f);
}

static void _diagnostics_render_magnetometers(diagnostics_page_state_t *state)
{
    if (state->magnetometer_rows[0].value == NULL)
    {
        return;
    }
    power_service_diagnostics_t diagnostics;
    if (power_service_get_diagnostics(&diagnostics) != ESP_OK)
    {
        for (size_t i = 0U; i < 2U; ++i)
        {
            _diagnostics_set(&state->magnetometer_rows[i],
                             APP_UI_COLOR_WARNING, "不可用");
        }
        return;
    }
    for (size_t i = 0U; i < 2U; ++i)
    {
        if (!diagnostics.valid[i])
        {
            _diagnostics_set(&state->magnetometer_rows[i],
                             APP_UI_COLOR_WARNING, "不可用");
            continue;
        }
        char text[64];
        snprintf(text, sizeof(text), "X %+d Y %+d Z %+d µT",
                 _diagnostics_round_ut(diagnostics.field_ut[i][0]),
                 _diagnostics_round_ut(diagnostics.field_ut[i][1]),
                 _diagnostics_round_ut(diagnostics.field_ut[i][2]));
        _diagnostics_set(&state->magnetometer_rows[i],
                         APP_UI_COLOR_SUCCESS, text);
    }
}

static void _diagnostics_render_motion(diagnostics_page_state_t *state)
{
    imu_service_motion_t motion;
    if (!state->motion.value || imu_service_get_motion(&motion) != ESP_OK)
    {
        return;
    }
    static const char *const names[] = {"暂无", "抬腕", "翻转", "摇动"};
    _diagnostics_set(&state->motion, APP_UI_COLOR_RAIN, names[motion.last]);
    char counts[80];
    snprintf(counts, sizeof(counts), "抬腕 %u · 翻转 %u · 摇动 %u",
             (unsigned)motion.raises, (unsigned)motion.flips, (unsigned)motion.shakes);
    _diagnostics_set(&state->gestures, APP_UI_COLOR_MUTED, counts);
}

static void _diagnostics_render_power(diagnostics_page_state_t *state)
{
    power_service_stats_t stats;
    if (!state->cell.value || power_service_get_stats(&stats) != ESP_OK)
    {
        return;
    }
    char text[80] = "--";
    power_service_snapshot_t sample;
    if (power_service_get_snapshot(&sample) == ESP_OK && sample.valid && sample.info.battery_current_valid)
    {
        const int ma = sample.info.battery_current_ma;
        snprintf(text, sizeof(text), "%u mV · %s%d mA · %u mW", (unsigned)sample.info.battery_voltage_mv,
                 ma > 0 ? "+" : "", ma, (unsigned)sample.battery_power_mw);
    }
    _diagnostics_set(&state->cell, APP_UI_COLOR_RAIN, text);
    for (unsigned i = 0; i < POWER_MODE_COUNT; ++i)
    {
        const power_mode_usage_t *usage = &stats.modes[i];
        const unsigned seconds = (unsigned)(usage->duration_ms / 1000);
        char average[24] = "--";
        if (usage->samples)
        {
            snprintf(average, sizeof(average), "%s%d mA", usage->average_ma > 0 ? "+" : "",
                     (int)usage->average_ma);
        }
        snprintf(text, sizeof(text), "%02u:%02u:%02u · %s",
                 seconds / 3600, seconds / 60 % 60, seconds % 60, average);
        _diagnostics_set(&state->modes[i], APP_UI_COLOR_MUTED, text);
    }
    static const char *const reasons[] = {"暂无", "按键", "抬腕", "计时器", "其他", "失败"};
    snprintf(text, sizeof(text), "%u 次 · %s", (unsigned)stats.wake_count, reasons[stats.last_wake]);
    _diagnostics_set(&state->wakes, APP_UI_COLOR_RAIN, text);
    const unsigned failed = stats.wakes[POWER_WAKE_FAILED];
    snprintf(text, sizeof(text), "%u 次", failed);
    _diagnostics_set(&state->failures, failed ? APP_UI_COLOR_WARNING : APP_UI_COLOR_MUTED, text);
}

static void _diagnostics_render(diagnostics_page_state_t *state)
{
    imu_service_snapshot_t imu;
    const bool imu_ready = imu_service_get_snapshot(&imu) == ESP_OK && imu.valid;
    _diagnostics_set(&state->rows[0], imu_ready ? APP_UI_COLOR_SUCCESS :
                     APP_UI_COLOR_WARNING,
                     imu_ready ? "有效采样" : "不可用");
    const bool audio_available = audio_service_is_available();
    const bool audio_busy = audio_available && audio_service_is_leased();
    _diagnostics_set(&state->rows[1],
                     audio_available ?
                     (audio_busy ? APP_UI_COLOR_SUN :
                      APP_UI_COLOR_SUCCESS) : APP_UI_COLOR_WARNING,
                     audio_available ?
                     (audio_busy ? "占用中" : "可用") :
                     "不可用");
    const bool sd_mounted = sd_storage_service_is_mounted();
    _diagnostics_set(&state->rows[2],
                     sd_mounted ? APP_UI_COLOR_SUCCESS :
                     APP_UI_COLOR_SUN,
                     sd_mounted ? "已挂载" : "未挂载");
    const time_service_quality_t quality = time_service_get_quality();
    _diagnostics_set(&state->rows[3],
                     quality == TIME_SERVICE_QUALITY_INVALID ?
                     APP_UI_COLOR_SUN : APP_UI_COLOR_SUCCESS,
                     quality == TIME_SERVICE_QUALITY_INVALID ?
                     "未校准" : "有效");
    connectivity_manager_status_snapshot_t wifi;
    if (connectivity_manager_get_status(&wifi) == ESP_OK)
    {
        const bool connected = wifi.state == CONNECTIVITY_MANAGER_STATE_IP_READY;
        const char *text = connected ?
                           (wifi.ssid[0] != '\0' ? wifi.ssid : "已连接") :
                           (wifi.available ? "未连接" : "不可用");
        _diagnostics_set(&state->rows[4],
                         connected ? APP_UI_COLOR_SUCCESS :
                         (wifi.available ? APP_UI_COLOR_MUTED :
                          APP_UI_COLOR_WARNING), text);
    }
    else
    {
        _diagnostics_set(&state->rows[4], APP_UI_COLOR_WARNING, "不可用");
    }
    device_link_service_status_t bluetooth;
    if (device_link_service_get_status(&bluetooth) == ESP_OK && bluetooth.available)
    {
        const bool caution = bluetooth.revoke_pending || bluetooth.active ||
                             bluetooth.binding_unknown;
        _diagnostics_set(&state->rows[5],
                         caution ? APP_UI_COLOR_SUN :
                         bluetooth.bound ? APP_UI_COLOR_SUCCESS :
                         APP_UI_COLOR_MUTED,
                         bluetooth.revoke_pending ? "解绑中" :
                         bluetooth.binding_unknown ? "待确认" :
                         bluetooth.bound ? "已绑定" :
                         bluetooth.active ? "绑定窗口" : "未绑定");
    }
    else
    {
        _diagnostics_set(&state->rows[5], APP_UI_COLOR_WARNING, "不可用");
    }
    _diagnostics_render_magnetometers(state);
    _diagnostics_render_motion(state);
    _diagnostics_render_power(state);
}

static void _diagnostics_refresh(lv_timer_t *timer)
{
    _diagnostics_render(lv_timer_get_user_data(timer));
}

static void _diagnostics_add_row(diagnostics_page_state_t *state,
                                 diagnostics_row_t *row, const char *title,
                                 bool hairline)
{
    lv_obj_t *line = lv_obj_create(state->page.content);
    lv_obj_remove_style_all(line);
    lv_obj_set_width(line, LV_PCT(100));
    lv_obj_set_height(line, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(line, 10, 0);
    lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line, 10, 0);
    if (hairline)
    {
        lv_obj_set_style_border_side(line, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(line, 1, 0);
        lv_obj_set_style_border_color(line,
                                      lv_color_hex(APP_UI_COLOR_HAIRLINE), 0);
        lv_obj_set_style_border_opa(line, LV_OPA_COVER, 0);
    }
    app_ui_make_passive(line, false);

    row->dot = lv_obj_create(line);
    lv_obj_remove_style_all(row->dot);
    lv_obj_set_size(row->dot, 5, 22);
    lv_obj_set_style_radius(row->dot, 2, 0);
    lv_obj_set_style_bg_color(row->dot,
                              lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_obj_set_style_bg_opa(row->dot, LV_OPA_COVER, 0);
    app_ui_make_passive(row->dot, false);

    lv_obj_t *name = lv_label_create(line);
    lv_label_set_text(name, title);
    lv_obj_set_style_text_color(name, lv_color_hex(APP_UI_COLOR_MUTED), 0);
    lv_obj_set_style_text_font(name, app_ui_font(APP_THEME_FONT_BODY), 0);

    row->value = lv_label_create(line);
    lv_obj_set_width(row->value, 0);
    lv_obj_set_flex_grow(row->value, 1);
    lv_label_set_long_mode(row->value, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(row->value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_color(row->value, lv_color_hex(APP_UI_COLOR_TEXT),
                                0);
    lv_obj_set_style_text_font(row->value,
                               app_ui_font(APP_THEME_FONT_BODY), 0);
    lv_label_set_text(row->value, "");
}

static void _diagnostics_test_motor(lv_event_t *event)
{
    (void)event;
    (void)power_service_test_output(false);
}

static void _diagnostics_test_led(lv_event_t *event)
{
    (void)event;
    (void)power_service_test_output(true);
}

static void _diagnostics_mount(const app_manager_page_context_t *context)
{
    diagnostics_page_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "诊断", true);
    lv_obj_set_style_pad_row(state->page.content, 8, 0);
    lv_obj_set_style_pad_bottom(state->page.content, 16, 0);
    app_ui_apply_safe_padding(state->page.content, false, false, true);
    for (size_t index = 0U; index < 6U; ++index)
    {
        _diagnostics_add_row(state, &state->rows[index],
                             index == 2U && app_ui_has_internal_storage() ?
                             "NAND" : s_diagnostics_names[index], index != 0U);
    }
    power_service_diagnostics_t diagnostics;
    const bool power_diagnostics = power_service_get_diagnostics(&diagnostics) == ESP_OK;
    if (power_diagnostics)
    {
        (void)power_service_diagnostics_enable(true);
        _diagnostics_add_row(state, &state->magnetometer_rows[0],
                             "磁力计 1", true);
        _diagnostics_add_row(state, &state->magnetometer_rows[1],
                             "磁力计 2", true);
        lv_obj_t *test = app_ui_add_action(state->page.content, NULL, "振动自检", NULL,
                                           _diagnostics_test_motor, NULL);
        lv_obj_set_user_flag(test, APP_MANAGER_USER_FLAG_HAPTIC_CUSTOM, true);
        if (diagnostics.has_status_led)
        {
            lv_obj_t *led = app_ui_add_action(state->page.content, NULL, "状态灯自检", NULL,
                                              _diagnostics_test_led, NULL);
            lv_obj_set_user_flag(led, APP_MANAGER_USER_FLAG_HAPTIC_CUSTOM, true);
        }
    }
    imu_service_motion_t motion;
    if (imu_service_get_motion(&motion) == ESP_OK)
    {
        _diagnostics_add_row(state, &state->motion, "最近动作", true);
        _diagnostics_add_row(state, &state->gestures, "动作次数", true);
    }
    if (power_diagnostics)
    {
        _diagnostics_add_row(state, &state->cell, "电芯", true);
        (void)app_ui_add_body_label(state->page.content, "本次开机 · 时长与平均电流");
        static const char *const modes[] = {"亮屏", "暗屏", "熄屏", "待机"};
        for (unsigned i = 0; i < POWER_MODE_COUNT; ++i)
        {
            _diagnostics_add_row(state, &state->modes[i], modes[i], i != 0);
        }
        _diagnostics_add_row(state, &state->wakes, "待机唤醒", true);
        _diagnostics_add_row(state, &state->failures, "待机失败", true);
    }
    lv_obj_t *status = app_ui_add_body_label(state->page.content, "诊断页面仅供维护使用");
    lv_obj_set_style_text_font(status,
                               app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_text_color(status,
                                lv_color_hex(APP_UI_COLOR_MUTED), 0);
    state->refresh_timer = app_ui_timer_create_passive(_diagnostics_refresh, 1000U, state);
    _diagnostics_render(state);
}

static esp_err_t _diagnostics_pause(const app_manager_page_context_t *context)
{
    diagnostics_page_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    if (state->magnetometer_rows[0].value != NULL)
    {
        (void)power_service_diagnostics_enable(false);
    }
    return ESP_OK;
}

static void _diagnostics_resume(const app_manager_page_context_t *context)
{
    diagnostics_page_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    if (state->magnetometer_rows[0].value != NULL)
    {
        (void)power_service_diagnostics_enable(true);
    }
    _diagnostics_render(state);
}

static void _diagnostics_unmount(const app_manager_page_context_t *context)
{
    diagnostics_page_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    if (state->magnetometer_rows[0].value != NULL)
    {
        (void)power_service_diagnostics_enable(false);
    }
    app_ui_page_destroy(&state->page);
    memset(state->rows, 0, sizeof(state->rows));
    memset(state->magnetometer_rows, 0, sizeof(state->magnetometer_rows));
}

static const app_manager_page_ops_t s_diagnostics_ops =
{
    .mount = _diagnostics_mount,
    .resume = _diagnostics_resume,
    .pause = _diagnostics_pause,
    .unmount = _diagnostics_unmount,
};

static const app_manager_page_definition_t s_diagnostics_definition =
{
    .ops = &s_diagnostics_ops,
    .memory_size = sizeof(diagnostics_page_state_t),
};

static const app_manager_page_route_t s_diagnostics_routes[] =
{
    {.page_id = "root", .definition = &s_diagnostics_definition, .user_data = NULL},
};

APP_MANAGER_APP_EXPORT_META(diagnostics, APP_IMAGE_DIAGNOSTICS_ICON, "诊断",
                            APP_MANAGER_ID_DIAGNOSTICS, "root",
                            APP_MANAGER_APP_FLAG_HIDDEN, s_diagnostics_routes,
                            90U, "维护信息");
