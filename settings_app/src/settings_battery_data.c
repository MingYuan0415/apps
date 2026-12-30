#include "settings_app_internal.h"

typedef struct settings_battery_data_state
{
    app_ui_page_t page;
    lv_obj_t *gauge_group;
    lv_obj_t *pmu_group;
    lv_obj_t *state_value;
    lv_obj_t *voltage_value;
    lv_obj_t *current_value;
    lv_obj_t *power_value;
    lv_obj_t *remaining_value;
    lv_obj_t *full_value;
    lv_obj_t *design_value;
    lv_obj_t *avg_current_value;
    lv_obj_t *avg_power_value;
    lv_obj_t *cycles_value;
    lv_obj_t *health_value;
    lv_obj_t *temp_value;
    lv_obj_t *phase_value;
    lv_obj_t *sys_voltage_value;
    lv_obj_t *vbus_value;
    lv_obj_t *vbus_row;
    lv_obj_t *note;
    lv_obj_t *pmu_temp_value;
    lv_timer_t *refresh_timer;
} settings_battery_data_state_t;

_Static_assert(sizeof(settings_battery_data_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Battery data state exceeds arena");

static void _battery_data_int(lv_obj_t *label, int32_t value, bool valid, const char *unit)
{
    char text[24] = "--";
    if (valid)
    {
        (void)snprintf(text, sizeof(text), "%ld%s", (long)value, unit);
    }
    app_ui_label_set_text_if(label, text);
}

static void _battery_data_decic(lv_obj_t *label, int32_t value, bool valid)
{
    char text[24] = "--";
    if (valid && value >= -500 && value <= 1500)
    {
        const int32_t abs_value = value < 0 ? -value : value;
        (void)snprintf(text, sizeof(text), "%s%ld.%ld °C", value < 0 ? "-" : "",
                       (long)(abs_value / 10), (long)(abs_value % 10));
    }
    app_ui_label_set_text_if(label, text);
}

static void _battery_data_mv(lv_obj_t *label, uint16_t value, bool valid)
{
    char text[16] = "--";
    if (valid)
    {
        (void)snprintf(text, sizeof(text), "%u.%03u V", value / 1000U, value % 1000U);
    }
    app_ui_label_set_text_if(label, text);
}

static void _battery_data_gauge(settings_battery_data_state_t *state,
                                const power_gauge_snapshot_t *gauge)
{
    lv_obj_set_hidden(state->gauge_group, !gauge->supported);
    const int32_t *v = gauge->values;
    const bool remaining = power_gauge_valid(gauge, POWER_GAUGE_REMAINING_MAH) &&
                           v[POWER_GAUGE_REMAINING_MAH] >= 0;
    const bool full = power_gauge_valid(gauge, POWER_GAUGE_FULL_MAH) &&
                      v[POWER_GAUGE_FULL_MAH] >= 0;
    _battery_data_int(state->remaining_value, v[POWER_GAUGE_REMAINING_MAH],
                      remaining && (!full || v[POWER_GAUGE_REMAINING_MAH] <= v[POWER_GAUGE_FULL_MAH]), " mAh");
    _battery_data_int(state->full_value, v[POWER_GAUGE_FULL_MAH], full, " mAh");
    if (gauge->profile_mismatch)
    {
        app_ui_label_set_text_if(state->design_value, "未匹配");
    }
    else
    {
        _battery_data_int(state->design_value, v[POWER_GAUGE_DESIGN_MAH],
                          power_gauge_valid(gauge, POWER_GAUGE_DESIGN_MAH) &&
                          v[POWER_GAUGE_DESIGN_MAH] > 0, " mAh");
    }
    _battery_data_int(state->avg_current_value, v[POWER_GAUGE_AVERAGE_MA],
                      power_gauge_valid(gauge, POWER_GAUGE_AVERAGE_MA), " mA");
    _battery_data_int(state->avg_power_value, v[POWER_GAUGE_AVERAGE_MW],
                      power_gauge_valid(gauge, POWER_GAUGE_AVERAGE_MW), " mW");
    _battery_data_int(state->cycles_value, v[POWER_GAUGE_CYCLES],
                      power_gauge_valid(gauge, POWER_GAUGE_CYCLES) &&
                      v[POWER_GAUGE_CYCLES] >= 0, "");
    _battery_data_int(state->health_value, v[POWER_GAUGE_HEALTH_PERCENT],
                      power_gauge_valid(gauge, POWER_GAUGE_HEALTH_PERCENT) &&
                      v[POWER_GAUGE_HEALTH_PERCENT] >= 0 &&
                      v[POWER_GAUGE_HEALTH_PERCENT] <= 100, "%");
    _battery_data_decic(state->temp_value, v[POWER_GAUGE_INTERNAL_DECIC],
                        power_gauge_valid(gauge, POWER_GAUGE_INTERNAL_DECIC));
}

static const char *_battery_data_phase(power_charge_phase_t phase)
{
    switch (phase)
    {
    case POWER_CHARGE_TRICKLE:
        return "涓流";
    case POWER_CHARGE_PRECHARGE:
        return "预充";
    case POWER_CHARGE_CONSTANT_CURRENT:
        return "恒流";
    case POWER_CHARGE_CONSTANT_VOLTAGE:
        return "恒压";
    case POWER_CHARGE_COMPLETE:
        return "充满";
    case POWER_CHARGE_STOPPED:
        return "停止";
    default:
        return "未知";
    }
}

static void _battery_data_refresh(settings_battery_data_state_t *state)
{
    power_service_snapshot_t sample = {0};
    power_gauge_snapshot_t gauge = {0};
    const bool valid = power_service_get_snapshot(&sample) == ESP_OK && sample.valid;
    (void)power_service_get_gauge(&gauge);
    const bool cell = valid && sample.info.battery_percent >= 0;
    if (!cell)
    {
        gauge.valid_mask = 0;
        gauge.profile_mismatch = false;
    }
    _battery_data_gauge(state, &gauge);
    const char *status = !cell ? (valid ? "未检测到" : "读取失败") :
                         sample.info.is_charging ? "充电中" :
                         sample.info.is_discharging ? "放电中" :
                         sample.info.battery_full ? "已充满" : sample.info.is_vbus_connected ? "外部供电" : "空闲";
    app_ui_label_set_text_if(state->state_value, status);
    _battery_data_mv(state->voltage_value, sample.info.battery_voltage_mv, cell && sample.info.battery_voltage_mv);
    char text[24] = "--";
    if (cell && sample.info.battery_current_valid)
    {
        (void)snprintf(text, sizeof(text), "%+d mA", (int)sample.info.battery_current_ma);
    }
    app_ui_label_set_text_if(state->current_value, text);
    text[0] = '\0';
    if (cell && sample.info.battery_current_valid)
    {
        (void)snprintf(text, sizeof(text), "%lu mW", (unsigned long)sample.battery_power_mw);
    }
    app_ui_label_set_text_if(state->power_value, text[0] ? text : "--");

    const bool pmu = valid && sample.info.pmu_present;
    if (pmu)
    {
        lv_obj_set_hidden(state->pmu_group, false);
    }
    app_ui_label_set_text_if(state->phase_value, pmu && cell ? _battery_data_phase(sample.info.charge_phase) : "--");
    _battery_data_mv(state->sys_voltage_value, sample.info.system_voltage_mv, pmu);
    if (pmu && sample.info.is_vbus_connected)
    {
        lv_obj_set_hidden(state->vbus_row, false);
        _battery_data_mv(state->vbus_value, sample.info.vbus_voltage_mv, true);
    }
    else
    {
        lv_obj_set_hidden(state->vbus_row, true);
    }
    const char *note = gauge.profile_mismatch ?
                       "电量计参数未匹配，电量仅供参考。\n容量、健康度、循环和续航暂不可用。" :
                       gauge.supported ? "容量与健康度由电量计估算。\n设计容量取自芯片配置。" :
                       pmu ? "温度为电源管理芯片内部读数。" : "";
    app_ui_label_set_text_if(state->note, note);
    _battery_data_decic(state->pmu_temp_value, sample.info.pmu_temperature_decic,
                        pmu && sample.info.pmu_temperature_valid);
}

static void _battery_data_timer(lv_timer_t *timer)
{
    _battery_data_refresh(lv_timer_get_user_data(timer));
}

static void _battery_data_mount(const app_manager_page_context_t *context)
{
    settings_battery_data_state_t *state = context->state;
    memset(state, 0, sizeof(*state));
    app_ui_page_create(&state->page, "电池详情", true);
    lv_obj_t *basic = app_ui_group_create(state->page.content);
    state->state_value = settings_ui_add_detail(basic, "状态", "--");
    state->voltage_value = settings_ui_add_detail(basic, "电芯电压", "--");
    state->note = app_ui_add_body_label(state->page.content, "");
    lv_obj_set_style_text_font(state->note, app_ui_font(APP_THEME_FONT_SMALL), 0);
    state->gauge_group = app_ui_group_create(state->page.content);
    state->current_value = settings_ui_add_detail(state->gauge_group, "电芯电流", "--");
    state->power_value = settings_ui_add_detail(state->gauge_group, "电芯功率", "--");
    state->remaining_value = settings_ui_add_detail(state->gauge_group, "剩余容量", "--");
    state->full_value = settings_ui_add_detail(state->gauge_group, "满充容量", "--");
    state->design_value = settings_ui_add_detail(state->gauge_group, "设计容量", "--");
    state->avg_current_value = settings_ui_add_detail(state->gauge_group, "平均电流", "--");
    state->avg_power_value = settings_ui_add_detail(state->gauge_group, "平均功率", "--");
    state->cycles_value = settings_ui_add_detail(state->gauge_group, "循环次数", "--");
    state->health_value = settings_ui_add_detail(state->gauge_group, "健康度", "--");
    state->temp_value = settings_ui_add_detail(state->gauge_group, "芯片温度", "--");
    lv_obj_set_hidden(state->gauge_group, true);

    state->pmu_group = app_ui_group_create(state->page.content);
    state->phase_value = settings_ui_add_detail(state->pmu_group, "充电阶段", "--");
    state->sys_voltage_value = settings_ui_add_detail(state->pmu_group, "系统电压", "--");
    state->vbus_row = app_ui_group_add_value(state->pmu_group, "VBUS", "--", &state->vbus_value);
    state->pmu_temp_value = settings_ui_add_detail(state->pmu_group, "芯片温度", "--");
    lv_obj_set_hidden(state->pmu_group, true);
    lv_obj_t *legend = app_ui_add_body_label(state->gauge_group,
        "正值为充入，负值为放电。\n电芯功率取绝对值，温度来自电量计。");
    lv_obj_set_style_text_font(legend, app_ui_font(APP_THEME_FONT_SMALL), 0);
    lv_obj_set_style_pad_all(legend, APP_UI_CARD_PAD, 0);
    state->refresh_timer = app_ui_timer_create_passive(_battery_data_timer, 1000U, state);
    _battery_data_refresh(state);
}

static esp_err_t _battery_data_pause(const app_manager_page_context_t *context)
{
    settings_battery_data_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_pause(state->refresh_timer);
    }
    power_service_battery_enable(false);
    return ESP_OK;
}

static void _battery_data_resume(const app_manager_page_context_t *context)
{
    settings_battery_data_state_t *state = context->state;
    power_service_battery_enable(true);
    if (state->refresh_timer != NULL)
    {
        lv_timer_resume(state->refresh_timer);
    }
    _battery_data_refresh(state);
}

static void _battery_data_unmount(const app_manager_page_context_t *context)
{
    settings_battery_data_state_t *state = context->state;
    if (state->refresh_timer != NULL)
    {
        lv_timer_delete(state->refresh_timer);
        state->refresh_timer = NULL;
    }
    app_ui_page_destroy(&state->page);
}

static const app_manager_page_ops_t s_battery_data_ops =
{
    .mount = _battery_data_mount,
    .resume = _battery_data_resume,
    .pause = _battery_data_pause,
    .unmount = _battery_data_unmount,
};

const app_manager_page_definition_t settings_battery_data_definition =
{
    .ops = &s_battery_data_ops,
    .memory_size = sizeof(settings_battery_data_state_t),
};
