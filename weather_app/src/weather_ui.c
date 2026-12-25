#include "weather_app_internal.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "weather_background.h"
#include "time_service.h"
#include "esp_heap_caps.h"

static void _weather_ui_header(app_ui_page_t *page, bool overview)
{
    lv_obj_set_style_bg_opa(page->header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(page->title, lv_color_hex(WEATHER_COLOR_TEXT), 0);
    if (page->subtitle != NULL)
    {
        lv_obj_set_style_text_color(page->subtitle, lv_color_hex(WEATHER_COLOR_MUTED), 0);
    }
    if (overview)
    {
        lv_obj_set_style_text_align(page->title, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_align(page->subtitle, LV_TEXT_ALIGN_CENTER, 0);
    }
    const uint32_t count = lv_obj_get_child_count(page->header);
    for (uint32_t i = 0; i < count; ++i)
    {
        lv_obj_t *button = lv_obj_get_child(page->header, (int32_t)i);
        if (lv_obj_is_clickable(button))
        {
            lv_obj_set_style_bg_color(button, lv_color_hex(WEATHER_COLOR_TEXT), 0);
            lv_obj_set_style_bg_opa(button, 32, 0);
            lv_obj_set_style_bg_color(button, lv_color_hex(WEATHER_COLOR_SURFACE), LV_STATE_PRESSED);
            lv_obj_set_style_bg_opa(button, LV_OPA_60, LV_STATE_PRESSED);
            app_ui_icon_set_color(lv_obj_get_child(button, 0), WEATHER_COLOR_TEXT);
        }
    }
}

static bool _weather_ui_alloc_sky(weather_sky_t *sky, int32_t width, int32_t height,
                                  lv_color_format_t format)
{
    const size_t bytes = width * height * sizeof(uint16_t);
    sky->pixels = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (sky->pixels == NULL)
    {
        return false;
    }
    sky->source = (lv_image_dsc_t)
    {
        .header =
        {
            .magic = LV_IMAGE_HEADER_MAGIC, .cf = format,
            .w = width, .h = height, .stride = width * sizeof(uint16_t),
        },
        .data_size = bytes,
    };
    return true;
}

/* An opaque panel-sized image covers its entire object. Keep LVGL's cover
 * result before the base object checks its transparent background. */
static void _weather_ui_sky_cover(lv_event_t *event)
{
    if (lv_obj_get_style_image_opa(lv_event_get_target_obj(event), 0) == LV_OPA_COVER)
    {
        lv_event_stop_processing(event);
    }
}

void weather_ui_sky_create(weather_sky_t *sky, app_ui_page_t *page, bool overview,
                           lv_timer_cb_t tick, void *state)
{
    _weather_ui_header(page, overview);
    lv_obj_set_style_bg_color(page->root, lv_color_hex(WEATHER_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(page->content, LV_OPA_TRANSP, 0);
    sky->overview = overview;
    sky->clock = app_ui_timer_create_passive(tick, 1000U, state);
    lv_display_t *display = lv_obj_get_display(page->root);
    const int32_t width = lv_display_get_horizontal_resolution(display);
    const int32_t height = lv_display_get_vertical_resolution(display);
    const lv_color_format_t format = lv_display_get_color_format(display);
    const bool expanded = weather_background_can_expand(width, height) &&
                          (format == LV_COLOR_FORMAT_RGB565 || format == LV_COLOR_FORMAT_RGB565_SWAPPED) &&
                          _weather_ui_alloc_sky(sky, width, height, format);
    if (!expanded && !_weather_ui_alloc_sky(sky, WEATHER_SKY_WIDTH, WEATHER_SKY_HEIGHT, LV_COLOR_FORMAT_RGB565))
    {
        return;
    }
    sky->image = lv_image_create(page->root);
    if (sky->image == NULL)
    {
        heap_caps_free(sky->pixels);
        sky->pixels = NULL;
        return;
    }
    lv_obj_remove_style_all(sky->image);
    app_ui_make_passive(sky->image, false);
    lv_obj_set_ignore_layout(sky->image, true);
    lv_obj_set_floating(sky->image, true);
    if (expanded)
    {
        lv_obj_set_size(sky->image, width, height);
        lv_obj_add_event_cb(sky->image, _weather_ui_sky_cover, LV_EVENT_COVER_CHECK | LV_EVENT_PREPROCESS, NULL);
    }
    else
    {
        lv_obj_set_size(sky->image, LV_PCT(103), LV_PCT(103));
        lv_image_set_inner_align(sky->image, LV_IMAGE_ALIGN_COVER);
        lv_image_set_antialias(sky->image, true);
    }
    lv_obj_center(sky->image);
    lv_obj_move_to_index(sky->image, 0);
    lv_obj_set_hidden(sky->image, true);
}

void weather_ui_sky_update(weather_sky_t *sky, const weather_service_snapshot_t *snapshot,
                           bool previous_location, int hour)
{
    if (sky->image == NULL)
    {
        return;
    }
    const weather_service_current_t *current = snapshot != NULL && snapshot->current.meta.available ?
        &snapshot->current : NULL;
    weather_sky_selection_t next = {0};
    weather_theme_resolve(current != NULL ? current->condition_code : 0U, current != NULL,
                          previous_location, current != NULL && (current->meta.stale || current->meta.expired),
                          hour, hour >= 0, &next);
    if (sky->source.data != NULL && sky->selection.family == next.family &&
            sky->selection.phase == next.phase && sky->selection.motif == next.motif &&
            sky->selection.quality == next.quality)
    {
        return;
    }
    sky->selection = next;
    weather_background_paint(&next, sky->overview, sky->pixels);
    weather_background_expand(sky->pixels, sky->source.header.w, sky->source.header.h,
                              sky->source.header.cf == LV_COLOR_FORMAT_RGB565_SWAPPED);
    if (sky->source.data == NULL)
    {
        sky->source.data = (const uint8_t *)sky->pixels;
        lv_image_set_src(sky->image, &sky->source);
        lv_obj_set_hidden(sky->image, false);
    }
    lv_obj_invalidate(sky->image);
}

void weather_ui_clock_set_active(weather_sky_t *sky, bool active)
{
    if (sky->clock == NULL)
    {
        return;
    }
    if (active)
    {
        lv_timer_resume(sky->clock);
    }
    else
    {
        lv_timer_pause(sky->clock);
    }
}

time_t weather_ui_sky_detail(weather_sky_t *sky, const weather_service_snapshot_t *snapshot)
{
    struct tm local;
    const int hour = time_service_get_local(&local) == ESP_OK ? local.tm_hour : -1;
    weather_ui_sky_update(sky, snapshot, false, hour);
    const time_t now = hour >= 0 ? mktime(&local) : 0;
    return now > 0 ? now : 0;
}

void weather_ui_page_destroy(weather_sky_t *sky, app_ui_page_t *page)
{
    if (sky->clock != NULL)
    {
        lv_timer_delete(sky->clock);
    }
    app_ui_page_destroy(page);
    heap_caps_free(sky->pixels);
    *sky = (weather_sky_t)
    {
        0
    };
}

void weather_ui_status(lv_obj_t *label, const char *text, app_ui_status_t status)
{
    uint32_t color = WEATHER_COLOR_MUTED;
    if (status == APP_UI_STATUS_ERROR)
    {
        color = WEATHER_COLOR_WARNING;
    }
    else if (status == APP_UI_STATUS_WARNING)
    {
        color = WEATHER_COLOR_SUN;
    }
    else if (status == APP_UI_STATUS_ACCENT)
    {
        color = WEATHER_COLOR_RAIN;
    }
    else if (status == APP_UI_STATUS_SUCCESS)
    {
        color = WEATHER_COLOR_SUCCESS;
    }
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    app_ui_label_set_text_if(label, text);
}

lv_obj_t *weather_ui_action(lv_obj_t *parent, int flow, lv_event_cb_t callback, void *data)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    app_ui_click_only(button);
    lv_obj_set_size(button, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(button, APP_UI_CHIP_HEIGHT, 0);
    lv_obj_set_style_pad_all(button, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_pad_hor(button, APP_UI_GAP, 0);
    lv_obj_set_style_pad_gap(button, APP_UI_GAP_TIGHT, 0);
    lv_obj_set_style_radius(button, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_bg_opa(button, WEATHER_PANEL_OPA, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button, lv_color_hex(WEATHER_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(WEATHER_COLOR_SURFACE_HI), LV_STATE_PRESSED);
    lv_obj_set_flex_flow(button, flow);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, data);
    return button;
}

static lv_obj_t *_weather_ui_label(lv_obj_t *parent, app_theme_font_id_t font_id, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, app_ui_font(font_id), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

lv_obj_t *weather_ui_caption(lv_obj_t *parent, const char *text, uint32_t color)
{
    lv_obj_t *label = _weather_ui_label(parent, APP_THEME_FONT_SMALL, color);
    lv_label_set_text(label, text);
    return label;
}

lv_obj_t *weather_ui_symbol(lv_obj_t *parent, const char *symbol, uint32_t color)
{
    lv_obj_t *label = weather_ui_symbol_label(parent);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, symbol);
    return label;
}

void weather_ui_week_range(const weather_service_daily_t *daily, int32_t *low, int32_t *high)
{
    *low = daily->items[0].minimum_temperature_tenths_c;
    *high = daily->items[0].maximum_temperature_tenths_c;
    for (uint8_t index = 1U; index < daily->count; ++index)
    {
        const weather_service_day_t *day = &daily->items[index];
        if (day->minimum_temperature_tenths_c < *low)
        {
            *low = day->minimum_temperature_tenths_c;
        }
        if (day->maximum_temperature_tenths_c > *high)
        {
            *high = day->maximum_temperature_tenths_c;
        }
    }
}

lv_obj_t *weather_ui_text_label(lv_obj_t *parent,
                                app_theme_font_id_t font_id)
{
    return _weather_ui_label(parent, font_id, WEATHER_COLOR_TEXT);
}

lv_obj_t *weather_ui_symbol_label(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, LV_FONT_DEFAULT, 0);
    return label;
}

lv_obj_t *weather_ui_surface(lv_obj_t *parent, int32_t height)
{
    lv_obj_t *surface = lv_obj_create(parent);
    lv_obj_remove_style_all(surface);
    lv_obj_set_width(surface, LV_PCT(100));
    lv_obj_set_height(surface, height);
    lv_obj_set_style_bg_color(surface, lv_color_hex(WEATHER_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(surface, WEATHER_PANEL_OPA, 0);
    lv_obj_set_style_radius(surface, APP_UI_RADIUS_CARD, 0);
    lv_obj_set_style_pad_all(surface, 12, 0);
    app_ui_make_passive(surface, false);
    return surface;
}

lv_obj_t *weather_ui_container(lv_obj_t *parent, int32_t height,
                               int flex_flow)
{
    lv_obj_t *container = lv_obj_create(parent);
    lv_obj_remove_style_all(container);
    lv_obj_set_width(container, LV_PCT(100));
    lv_obj_set_height(container, height);
    lv_obj_set_flex_flow(container, flex_flow);
    app_ui_make_passive(container, false);
    return container;
}

bool weather_ui_set_icon(lv_obj_t *image, uint16_t code)
{
    if (!app_weather_ui_set_image(image, code, true))
    {
        return false;
    }
    uint32_t color = WEATHER_COLOR_TEXT;
    switch (app_weather_ui_image_id(code, true))
    {
    case APP_IMAGE_WEATHER_CLEAR_DAY_SMALL:
    case APP_IMAGE_WEATHER_PARTLY_DAY_SMALL:
    case APP_IMAGE_WEATHER_HOT_SMALL:
    case APP_IMAGE_WEATHER_THUNDER_SMALL:
        color = WEATHER_COLOR_SUN;
        break;
    case APP_IMAGE_WEATHER_RAIN_SMALL:
    case APP_IMAGE_WEATHER_HEAVY_RAIN_SMALL:
    case APP_IMAGE_WEATHER_DRIZZLE_SMALL:
    case APP_IMAGE_WEATHER_FREEZING_RAIN_SMALL:
    case APP_IMAGE_WEATHER_SLEET_SMALL:
    case APP_IMAGE_WEATHER_HAIL_SMALL:
        color = WEATHER_COLOR_RAIN;
        break;
    default:
        break;
    }
    app_ui_icon_set_color(image, color);
    return true;
}

lv_obj_t *weather_ui_small_icon(lv_obj_t *parent, uint16_t code)
{
    lv_obj_t *image = lv_image_create(parent);
    app_ui_make_passive(image, false);
    lv_obj_set_size(image, 40, 40);
    if (weather_ui_set_icon(image, code))
    {
        return image;
    }
    lv_obj_delete(image);
    lv_obj_t *fallback = weather_ui_symbol_label(parent);
    lv_obj_set_size(fallback, 40, 40);
    lv_obj_set_style_text_align(fallback, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(fallback, lv_color_hex(WEATHER_COLOR_RAIN), 0);
    lv_label_set_text(fallback, LV_SYMBOL_IMAGE);
    return fallback;
}

void weather_ui_format_time(const weather_service_time_t *source,
                            const char *format, char *output,
                            size_t output_size)
{
    time_t adjusted = (time_t)(source->epoch_seconds +
                               (int64_t)source->offset_minutes * 60);
    struct tm value;
    if (source->epoch_seconds <= 0 || gmtime_r(&adjusted, &value) == NULL ||
            strftime(output, output_size, format, &value) == 0U)
    {
        if (output_size > 0U)
        {
            output[0] = '\0';
        }
    }
}

void weather_ui_format_dataset_time(
    const weather_service_dataset_meta_t *meta, char *output,
    size_t output_size)
{
    const weather_service_time_t *time = &meta->updated_at;
    if (time->epoch_seconds <= 0)
    {
        time = &meta->fetched_at;
    }
    weather_ui_format_time(time, "%m-%d %H:%M", output, output_size);
}

const char *weather_ui_state_short_text(weather_service_state_t state)
{
    switch (state)
    {
    case WEATHER_SERVICE_STATE_UNCONFIGURED:
        return "服务未配置";
    case WEATHER_SERVICE_STATE_WAITING_NETWORK:
        return "等待网络";
    case WEATHER_SERVICE_STATE_LOCATING:
        return "正在定位";
    case WEATHER_SERVICE_STATE_UPDATING:
        return "正在更新";
    case WEATHER_SERVICE_STATE_READY:
        return "";
    case WEATHER_SERVICE_STATE_DEGRADED:
        return "服务降级";
    case WEATHER_SERVICE_STATE_AUTH_ERROR:
        return "认证失败";
    case WEATHER_SERVICE_STATE_RATE_LIMITED:
        return "请求受限";
    case WEATHER_SERVICE_STATE_SUSPENDED:
        return "服务已暂停";
    case WEATHER_SERVICE_STATE_ERROR:
    default:
        return "天气不可用";
    }
}

app_ui_status_t weather_ui_state_color(weather_service_state_t state)
{
    if (state == WEATHER_SERVICE_STATE_READY)
    {
        return APP_UI_STATUS_SUCCESS;
    }
    if (state == WEATHER_SERVICE_STATE_LOCATING ||
            state == WEATHER_SERVICE_STATE_UPDATING ||
            state == WEATHER_SERVICE_STATE_WAITING_NETWORK)
    {
        return APP_UI_STATUS_ACCENT;
    }
    if (state == WEATHER_SERVICE_STATE_DEGRADED ||
            state == WEATHER_SERVICE_STATE_RATE_LIMITED ||
            state == WEATHER_SERVICE_STATE_SUSPENDED)
    {
        return APP_UI_STATUS_WARNING;
    }
    return APP_UI_STATUS_ERROR;
}

void weather_ui_release_snapshot(
    const weather_service_snapshot_t **snapshot)
{
    if (*snapshot != NULL)
    {
        weather_service_snapshot_release(*snapshot);
        *snapshot = NULL;
    }
}

bool weather_ui_alerts_changed(const weather_service_alerts_t *old,
                               const weather_service_alerts_t *next)
{
    if (old->meta.available != next->meta.available ||
            old->meta.stale != next->meta.stale || old->meta.expired != next->meta.expired ||
            old->count != next->count || old->truncated != next->truncated)
    {
        return true;
    }
    for (uint8_t index = 0; index < next->count; ++index)
    {
        const weather_service_alert_t *before = &old->items[index];
        const weather_service_alert_t *after = &next->items[index];
        if (before->key != after->key ||
                before->issued_at.epoch_seconds != after->issued_at.epoch_seconds ||
                before->starts_at.epoch_seconds != after->starts_at.epoch_seconds ||
                before->starts_at.offset_minutes != after->starts_at.offset_minutes ||
                before->ends_at.epoch_seconds != after->ends_at.epoch_seconds ||
                before->ends_at.offset_minutes != after->ends_at.offset_minutes ||
                strcmp(before->title, after->title) != 0 ||
                strcmp(before->severity, after->severity) != 0 ||
                strcmp(before->status, after->status) != 0)
        {
            return true;
        }
    }
    return false;
}

static uint32_t _weather_ui_changes(const weather_service_snapshot_t *old,
                                    const weather_service_snapshot_t *next, bool root)
{
    if (old == NULL || next == NULL)
    {
        return UINT32_MAX;
    }
    if (old == next)
    {
        return 0U;
    }
    uint32_t changes = old->available_mask ^ next->available_mask;
    if (root && memcmp(&old->location, &next->location, sizeof(next->location)) != 0)
    {
        changes |= WEATHER_SERVICE_DATA_LOCATION;
    }
    if (memcmp(&old->current, &next->current, sizeof(next->current)) != 0)
    {
        changes |= WEATHER_SERVICE_DATA_CURRENT;
    }
    if (old->hourly.count != next->hourly.count ||
            memcmp(&old->hourly.meta, &next->hourly.meta, sizeof(next->hourly.meta)) != 0 ||
            memcmp(old->hourly.items, next->hourly.items,
                   next->hourly.count * sizeof(next->hourly.items[0])) != 0)
    {
        changes |= WEATHER_SERVICE_DATA_HOURLY;
    }
    if (old->daily.count != next->daily.count ||
            memcmp(&old->daily.meta, &next->daily.meta, sizeof(next->daily.meta)) != 0 ||
            memcmp(old->daily.items, next->daily.items,
                   next->daily.count * sizeof(next->daily.items[0])) != 0)
    {
        changes |= WEATHER_SERVICE_DATA_DAILY;
    }
    if (root && weather_ui_alerts_changed(&old->alerts, &next->alerts))
    {
        changes |= WEATHER_SERVICE_DATA_ALERTS;
    }
    return changes;
}

uint32_t weather_ui_sync_snapshot(const weather_service_snapshot_t **snapshot,
                                  bool *previous_location)
{
    const weather_service_snapshot_t *next = NULL;
    bool previous = false;
    if (previous_location != NULL)
    {
        (void)weather_service_display_acquire(&next, &previous);
    }
    else
    {
        (void)weather_service_snapshot_acquire(&next);
    }
    const bool root = previous_location != NULL;
    const bool full = root && *previous_location != previous;
    const uint32_t changes = full ? UINT32_MAX : _weather_ui_changes(*snapshot, next, root);
    if (root)
    {
        *previous_location = previous;
    }
    weather_ui_release_snapshot(snapshot);
    *snapshot = next;
    return changes;
}

esp_err_t weather_ui_unsubscribe(event_bus_sub_handle_t *subscription)
{
    if (*subscription == EVENT_BUS_SUB_HANDLE_INVALID)
    {
        return ESP_OK;
    }
    esp_err_t result = event_bus_unsubscribe(*subscription);
    if (result == ESP_OK || result == ESP_ERR_NOT_FOUND)
    {
        *subscription = EVENT_BUS_SUB_HANDLE_INVALID;
        return ESP_OK;
    }
    return result;
}

bool weather_ui_is_snapshot_event(event_bus_msg_id_t msg_id,
                                  uint32_t sub_type, const void *payload,
                                  size_t payload_size)
{
    return msg_id == WEATHER_SERVICE_MSG &&
           sub_type == WEATHER_SERVICE_MSG_SUB_TYPE_SNAPSHOT &&
           payload != NULL && payload_size == sizeof(weather_service_event_t);
}
