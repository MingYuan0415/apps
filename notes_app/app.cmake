set(MT_APP_ID notes)
set(MT_APP_REQUIRED FALSE)
set(MT_APP_HIDDEN FALSE)
set(MT_APP_SOURCES
    src/notes_app.c
    src/notes_store.c
    src/notes_job.c
    src/notes_list_page.c
    src/notes_editor_page.c
)
set(MT_APP_INCLUDE_DIRS src)
set(MT_APP_PRIVATE_REQUIRES
    app_core
    app_theme
    app_storage
    chore_service
    freertos
    lvgl__lvgl
    mt_log
)
set(MT_APP_CAPABILITIES "")
set(MT_APP_RESOURCE_MANIFEST resource_manifest.cmake)
set(MT_APP_RESET_HOOK "")
