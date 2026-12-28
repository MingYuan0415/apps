set(MT_APP_ID home)
set(MT_APP_REQUIRED TRUE)
set(MT_APP_HIDDEN FALSE)
set(MT_APP_SOURCES
    src/home_app.c
    src/home_face.c
    src/home_aquarium.c
    src/home_artwork.c
    src/home_school.c
    src/home_photo.c
    src/home_styles_page.c
    src/home_weather.c
    src/home_quick_page.c
    src/home_app_persistence.c
    src/home_shortcuts.c
    src/home_shortcuts_page.c
)
set(MT_APP_INCLUDE_DIRS src)
set(MT_APP_PRIVATE_REQUIRES
    app_core
    app_theme
    chore_service
    event_bus
    heap
    lvgl__lvgl
    mt_log
    nv_storage
    nvs_flash
    photo_service
    power_service
    time_service
    weather_service
)
set(MT_APP_CAPABILITIES media)
set(MT_APP_RESOURCE_MANIFEST resource_manifest.cmake)
set(MT_APP_RESET_HOOK home_app_persistence_reset)
