set(MT_APP_ID compass)
set(MT_APP_REQUIRED FALSE)
set(MT_APP_HIDDEN FALSE)
set(MT_APP_SOURCES
    src/compass_app.c
    src/compass_app_persistence.c
    src/compass_dial.c
    src/compass_math.c
    src/compass_sweep.c
)
set(MT_APP_INCLUDE_DIRS src)
set(MT_APP_PRIVATE_REQUIRES
    app_core
    app_theme
    chore_service
    esp_timer
    heap
    imu_service
    lvgl__lvgl
    nv_storage
    power_service
)
set(MT_APP_CAPABILITIES imu magnetometer)
set(MT_APP_RESOURCE_MANIFEST resource_manifest.cmake)
set(MT_APP_RESET_HOOK compass_app_persistence_reset)
