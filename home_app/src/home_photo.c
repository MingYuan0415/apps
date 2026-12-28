#include "home_photo.h"

#include "app_image_ids.h"
#include "app_ui.h"
#include "home_artwork.h"

#define HOME_PHOTO_ATTEMPTS 3U

static void _home_photo_show(home_photo_t *photo, const photo_result_t *result)
{
    lv_obj_set_style_bg_opa(photo->shade, result != NULL ? LV_OPA_60 : LV_OPA_TRANSP, 0);
    if (result == NULL)
    {
        const uint32_t id = photo->preview ? APP_IMAGE_HOME_LIGHTHOUSE_CARD : APP_IMAGE_HOME_LIGHTHOUSE;
        (void)home_artwork_create(photo->container, id, NULL);
        return;
    }

    photo->descriptor = (lv_image_dsc_t)
    {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = result->width, .h = result->height, .stride = result->width * 2U
                  },
        .data_size = (uint32_t)result->width * result->height * 2U,
        .data = (const uint8_t *)result->pixels,
    };
    lv_obj_t *image = lv_image_create(photo->container);
    app_ui_make_passive(image, false);
    if (photo->preview)
    {
        /* Only the user's SD photo has no build-time thumbnail. */
        lv_obj_set_size(image, LV_PCT(100), LV_PCT(100));
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_COVER);
    }
    lv_image_set_src(image, &photo->descriptor);
}

void home_photo_create(home_photo_t *photo, lv_obj_t *parent, bool preview)
{
    photo->preview = preview;
    photo->container = lv_obj_create(parent);
    lv_obj_remove_style_all(photo->container);
    app_ui_make_passive(photo->container, false);
    lv_obj_set_size(photo->container, LV_PCT(100), LV_PCT(100));
    photo->shade = lv_obj_create(parent);
    lv_obj_remove_style_all(photo->shade);
    app_ui_make_passive(photo->shade, false);
    lv_obj_set_size(photo->shade, LV_PCT(100), LV_PCT(33));
    lv_obj_set_style_bg_color(photo->shade, lv_color_hex(0x06091A), 0);
    const photo_result_t *result = photo_service_poll(photo->current);
    if (result != NULL && result->generation != photo_service_generation())
    {
        photo_service_release(&photo->current);
        result = NULL;
    }
    if (result != NULL)
    {
        photo->generation = result->generation;
        photo->revision = result->revision;
    }
    _home_photo_show(photo, result);
}

static void _home_photo_drop_descriptor(home_photo_t *photo)
{
    if (photo->descriptor.data != NULL)
    {
        lv_image_cache_drop(&photo->descriptor);
        photo->descriptor.data = NULL;
    }
}

static void _home_photo_replace(home_photo_t *photo, photo_job_t *job)
{
    lv_obj_clean(photo->container);
    _home_photo_drop_descriptor(photo);
    photo_service_release(&photo->current);
    photo->current = job;
    _home_photo_show(photo, photo_service_poll(job));
}

void home_photo_select(home_photo_t *photo, photo_job_t *job)
{
    photo_service_release(&photo->load);
    const photo_result_t *result = photo_service_poll(job);
    photo->generation = result != NULL ? result->generation : 0;
    photo->revision = result != NULL ? result->revision : 0;
    photo->attempts = 0;
    _home_photo_replace(photo, job);
}

void home_photo_cache(const home_photo_t *photo, photo_job_t **cache)
{
    /* The outgoing screen may still draw its own reference during a slide. */
    if (*cache != photo->current)
    {
        photo_service_release(cache);
        *cache = photo_service_retain(photo->current);
    }
}

bool home_photo_refresh(home_photo_t *photo, const char *name)
{
    if (!name[0])
    {
        return false;
    }
    const uint32_t generation = photo_service_generation();
    const uint32_t revision = photo_service_revision();
    if (generation != photo->generation || revision != photo->revision)
    {
        photo_service_release(&photo->load);
        /* A new card invalidates the old pixels immediately. A content change
         * on the same card may be unrelated, e.g. a newly saved recording. */
        if (generation != photo->generation && photo->current != NULL)
        {
            _home_photo_replace(photo, NULL);
        }
        photo->generation = generation;
        photo->revision = revision;
        photo->attempts = generation != 0 ? HOME_PHOTO_ATTEMPTS : 0;
    }
    if (photo->attempts == 0)
    {
        return false;
    }

    esp_err_t err;
    if (photo->load == NULL)
    {
        lv_display_t *display = lv_obj_get_display(photo->container);
        err = photo_service_load_exact(&photo->load, name, generation, revision,
                                       lv_display_get_horizontal_resolution(display),
                                       lv_display_get_vertical_resolution(display));
        if (err == ESP_OK || err == ESP_ERR_TIMEOUT)
        {
            return true;
        }
    }
    else
    {
        const photo_result_t *result = photo_service_poll(photo->load);
        if (result == NULL)
        {
            return true;
        }
        err = result->error;
        if (err == ESP_OK)
        {
            _home_photo_replace(photo, photo->load);
            photo->load = NULL;
            photo->attempts = 0;
            return false;
        }
        photo_service_release(&photo->load);
    }

    /* Returning to the one-second foreground tick spaces out transient retries. */
    if (err == ESP_FAIL || err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NO_MEM)
    {
        --photo->attempts;
        return false;
    }
    photo->attempts = 0;
    if (photo->current != NULL)
    {
        _home_photo_replace(photo, NULL);
    }
    return false;
}

void home_photo_pause(home_photo_t *photo)
{
    photo_service_release(&photo->load);
}

void home_photo_unmount(home_photo_t *photo)
{
    home_photo_pause(photo);
    _home_photo_drop_descriptor(photo);
    *photo = (home_photo_t)
    {
        .current = photo->current
    };
}
