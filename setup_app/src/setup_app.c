#include "setup_flow.h"
#include "app_image_ids.h"
#include "app_wifi_credentials.h"

static const app_manager_nav_request_t s_wifi_success =
{
    .operation = APP_MANAGER_NAV_OP_BACK_TO,
    .app_id = APP_MANAGER_ID_SETUP,
    .page_id = SETUP_ROOT,
};

static const app_manager_page_route_t s_setup_routes[] =
{
    {.page_id = SETUP_ROOT, .definition = &setup_root_definition},
    {.page_id = SETUP_PHONE, .definition = &setup_phone_definition, .transient = true},
    {.page_id = SETUP_WIFI, .definition = &setup_wifi_definition},
    {
        .page_id = APP_WIFI_CREDENTIALS_PAGE_ID, .definition = &app_wifi_credentials_page_definition,
        .user_data = (void *)&s_wifi_success
    },
};

APP_MANAGER_APP_EXPORT_META(setup, APP_IMAGE_SETUP_ICON, "连接向导",
                            APP_MANAGER_ID_SETUP, SETUP_ROOT, APP_MANAGER_APP_FLAG_HIDDEN,
                            s_setup_routes, 60U, "连接手机与 Wi-Fi");
