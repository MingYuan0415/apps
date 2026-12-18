#define DBG_TAG "notes_app"
#include "mt_log.h"

#include "notes_app_internal.h"

#include "app_image_ids.h"
#include "app_manager.h"

#include <string.h>

static void _notes_navigation_complete(esp_err_t result, void *context)
{
    (void)context;
    if (result != ESP_OK)
    {
        LOG_W("notes navigation failed: %s", esp_err_to_name(result));
    }
}

bool notes_editor_arg_read(const app_manager_typed_blob_t *arguments,
                           notes_editor_arg_t *out)
{
    if (arguments == NULL || out == NULL ||
            arguments->version != APP_MANAGER_TYPED_BLOB_VERSION ||
            arguments->type != NOTES_EDITOR_ARG_TYPE ||
            arguments->size != sizeof(notes_editor_arg_t) ||
            arguments->reserved != 0U)
    {
        return false;
    }
    memcpy(out, arguments->payload, sizeof(*out));
    return true;
}

esp_err_t notes_open_editor(uint32_t note_id)
{
    const notes_editor_arg_t argument = {.note_id = note_id};
    const app_manager_nav_request_t request =
    {
        .operation = APP_MANAGER_NAV_OP_OPEN_PAGE,
        .app_id = APP_MANAGER_ID_NOTES,
        .page_id = "editor",
        .has_arguments = true,
        .arguments =
        {
            .version = APP_MANAGER_TYPED_BLOB_VERSION,
            .type = NOTES_EDITOR_ARG_TYPE,
            .size = sizeof(argument),
        },
        .transition = {.effect = APP_MANAGER_TRANSITION_DEFAULT},
    };
    app_manager_nav_request_t mutable_request = request;
    memcpy(mutable_request.arguments.payload, &argument, sizeof(argument));
    return app_manager_navigate_async(&mutable_request,
                                      _notes_navigation_complete, NULL);
}

static const app_manager_page_route_t s_notes_routes[] =
{
    {
        .page_id = "root",
        .definition = &notes_list_page_definition,
        .user_data = NULL,
    },
    {
        .page_id = "editor",
        .definition = &notes_editor_page_definition,
        .user_data = NULL,
    },
};

APP_MANAGER_APP_EXPORT_META(notes, APP_IMAGE_NOTES_ICON, "备忘录",
                            APP_MANAGER_ID_NOTES, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_notes_routes, 16U,
                            "待办与笔记");
