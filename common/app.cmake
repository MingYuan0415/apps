set(MT_APP_ID common)
set(MT_APP_REQUIRED TRUE)
set(MT_APP_HIDDEN TRUE)
set(MT_APP_SOURCES
    src/album_grid.c
    src/app_ui.c
    src/app_ui_ime.c
    src/app_ui_ime_dict.c
    src/app_ui_text.c
    src/app_ui_pull_refresh.c
    src/app_ui_toast.c
    src/apps_persistence.c
    src/app_weather_ui.c
    src/app_wifi_settle.c
    src/app_wifi_credentials.c
    src/app_wifi_credentials_page.c
)
set(MT_APP_INCLUDE_DIRS include)
set(MT_APP_PRIVATE_REQUIRES
    app_core
    app_theme
    connectivity_manager
    event_bus
    lvgl__lvgl
    mt_log
    nv_storage
    photo_service
)
set(MT_APP_CAPABILITIES "")
set(MT_APP_RESOURCE_MANIFEST resource_manifest.cmake)
set(MT_APP_RESET_HOOK "")
