cmake_minimum_required(VERSION 3.16)
project(apps_host_tests LANGUAGES C)

enable_testing()

set(APPS_SANITIZER "none" CACHE STRING
    "Host-test sanitizer: none, address, or thread")
set_property(CACHE APPS_SANITIZER PROPERTY STRINGS none address thread)
find_program(APPS_SETARCH setarch)
find_package(Threads REQUIRED)

function(configure_apps_host_target target)
    target_compile_features(${target} PRIVATE c_std_11)
    target_compile_options(${target} PRIVATE
        -include "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.h"
        -Wall
        -Wextra
        -Werror
        -Wpedantic
        -UNDEBUG
    )

    if(APPS_SANITIZER STREQUAL "address")
        target_compile_options(${target} PRIVATE
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
            -fsanitize=address,undefined
        )
        target_link_options(${target} PRIVATE
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
            -fsanitize=address,undefined
        )
    elseif(APPS_SANITIZER STREQUAL "thread")
        target_compile_options(${target} PRIVATE
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
            -fsanitize=thread
        )
        target_link_options(${target} PRIVATE
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
            -fsanitize=thread
        )
    elseif(NOT APPS_SANITIZER STREQUAL "none")
        message(FATAL_ERROR
            "Unsupported APPS_SANITIZER=${APPS_SANITIZER}")
    endif()
endfunction()

function(add_apps_host_test test_name target)
    if(APPS_SANITIZER STREQUAL "thread" AND APPS_SETARCH AND
            CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        add_test(NAME ${test_name} COMMAND
            ${APPS_SETARCH} x86_64 -R $<TARGET_FILE:${target}>)
    else()
        add_test(NAME ${test_name} COMMAND $<TARGET_FILE:${target}>)
    endif()
    set_tests_properties(${test_name} PROPERTIES TIMEOUT 10)
endfunction()

add_executable(app_ui_navigation_test
    app_ui_navigation_test.c
    lvgl_image_fake.c
    ../../common/src/app_ui.c
)

target_include_directories(app_ui_navigation_test PRIVATE
    include
    ../../common/include
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
)

target_compile_definitions(app_ui_navigation_test PRIVATE
    _GNU_SOURCE
    APPS_HOST_TRACK_OBJECT_PROPS=1
)
configure_apps_host_target(app_ui_navigation_test)
target_compile_options(app_ui_navigation_test PRIVATE
    -ffunction-sections
    -fdata-sections
)
target_link_options(app_ui_navigation_test PRIVATE
    -Wl,--gc-sections
)

add_apps_host_test(app_ui_navigation_test app_ui_navigation_test)

add_executable(app_ui_runtime_test
    app_ui_runtime_test.c
    ../../common/src/app_ui.c
    ../../common/src/app_ui_text.c
    ../../common/src/app_ui_pull_refresh.c
    ../../common/src/app_ui_toast.c
    ../../common/src/app_ui_ime.c
    ../../common/src/app_ui_ime_dict.c
)

target_include_directories(app_ui_runtime_test PRIVATE
    include
    ../../common/include
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
)

target_compile_definitions(app_ui_runtime_test PRIVATE
    _GNU_SOURCE
    APPS_HOST_TRACK_USER_FLAGS=1
)
configure_apps_host_target(app_ui_runtime_test)
target_compile_options(app_ui_runtime_test PRIVATE
    -ffunction-sections
    -fdata-sections
)
target_link_options(app_ui_runtime_test PRIVATE
    -Wl,--gc-sections
)

add_apps_host_test(app_ui_runtime_test app_ui_runtime_test)

add_executable(menu_app_test
    menu_app_test.c
    ../../common/src/app_ui.c
    ../../menu_app/src/menu_app.c
)

target_include_directories(menu_app_test PRIVATE
    include
    ../../common/include
    ../../menu_app/src
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
)

target_compile_definitions(menu_app_test PRIVATE
    _GNU_SOURCE
    APPS_HOST_RECORD_IMAGE_RECOLOR=1
    MENU_APP_TESTING=1
)
configure_apps_host_target(menu_app_test)
add_apps_host_test(menu_app_test menu_app_test)

add_executable(settings_factory_reset_page_test
    settings_factory_reset_page_test.c
    lvgl_image_fake.c
    ../../common/src/app_ui.c
    ../../common/src/app_ui_text.c
    ../../settings_app/src/settings_factory_reset_page.c
)

target_include_directories(settings_factory_reset_page_test PRIVATE
    include
    ../../common/include
    ../../settings_app/src
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
    ../../../middleware/components/factory_reset_service/include
    ../../../middleware/components/chore_service/include
)

target_compile_definitions(settings_factory_reset_page_test PRIVATE _GNU_SOURCE)
configure_apps_host_target(settings_factory_reset_page_test)

add_apps_host_test(settings_factory_reset_page_test
                   settings_factory_reset_page_test)

add_executable(files_pages_test
    files_pages_test.c
    ../../common/src/app_ui.c
    ../../common/src/app_ui_text.c
    ../../files_app/src/files_browse_page.c
    ../../files_app/src/files_detail_page.c
    ../../settings_app/src/settings_device_page.c
    ../../../middleware/components/network_service/src/network_service.c
    ../../settings_app/src/settings_storage_page.c
    ../../settings_app/src/settings_ui_common.c
    ../../recorder_app/src/recorder_shared.c
    ../../recorder_app/src/recorder_app.c
    ../../recorder_app/src/recorder_files_page.c
    ../../recorder_app/src/recorder_detail_page.c
)

target_include_directories(files_pages_test PRIVATE
    ../../../middleware/components/network_service/include
    include
    ../../common/include
    ../../files_app/src
    ../../settings_app/src
    ../../recorder_app/src
    ../../../middleware/components/recorder_service/include
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
    ../../../middleware/components/file_service/include
    ../../../middleware/components/factory_reset_service/include
    ../../../middleware/components/sd_storage_service/include
    ../../../middleware/components/connectivity_manager/include
    ../../../middleware/components/event_bus/include
    ../../../middleware/components/ble_runtime/include
    ../../../middleware/components/device_link_service/include
    ../../../middleware/components/power_service/include
    ../../../middleware/components/time_service/include
)

target_compile_definitions(files_pages_test PRIVATE _GNU_SOURCE)
configure_apps_host_target(files_pages_test)
target_link_libraries(files_pages_test PRIVATE m)
add_apps_host_test(files_pages_test files_pages_test)

add_executable(apps_persistence_test
    apps_persistence_test.c
    ../../common/src/apps_persistence.c
    ../../home_app/src/home_app_persistence.c
    ../../level_app/src/level_app_persistence.c
    ../../compass_app/src/compass_app_persistence.c
    ../../compass_app/src/compass_math.c
    ../../flybirds_app/src/flybirds_app_persistence.c
)

target_include_directories(apps_persistence_test PRIVATE
    include
    ../../common/include
    ../../home_app/src
    ../../level_app/src
    ../../compass_app/src
    ../../flybirds_app/src
    ../../../app_manager/app_core/include
    ../../../middleware/components/nv_storage/include
)

target_link_libraries(apps_persistence_test PRIVATE m)
configure_apps_host_target(apps_persistence_test)
target_compile_definitions(apps_persistence_test PRIVATE
    MT_PRODUCT_HAS_HOME_APP=1
    MT_PRODUCT_HAS_LEVEL_APP=1
    MT_PRODUCT_HAS_COMPASS_APP=1
    MT_PRODUCT_HAS_FLYBIRDS_APP=1
)

add_apps_host_test(apps_persistence_test apps_persistence_test)

add_executable(home_shortcuts_test
    home_shortcuts_test.c
    ../../home_app/src/home_app_persistence.c
    ../../home_app/src/home_shortcuts.c
)

target_include_directories(home_shortcuts_test PRIVATE
    ../../common/include
    include
    ../../home_app/src
    ../../../app_manager/app_core/include
    ../../../middleware/components/chore_service/include
    ../../../middleware/components/nv_storage/include
)

configure_apps_host_target(home_shortcuts_test)
target_compile_definitions(home_shortcuts_test PRIVATE
    HOME_SHORTCUTS_TESTING=1
)

add_apps_host_test(home_shortcuts_test home_shortcuts_test)

add_executable(home_school_test home_school_test.c ../../home_app/src/home_school.c)
target_include_directories(home_school_test PRIVATE ../../home_app/src)
target_link_libraries(home_school_test PRIVATE m)
configure_apps_host_target(home_school_test)
add_apps_host_test(home_school_test home_school_test)

add_executable(setup_wifi_adapter_test
    setup_wifi_adapter_test.c
    ../../setup_app/src/setup_wifi_adapter.c
)

target_include_directories(setup_wifi_adapter_test PRIVATE
    include
    ../../../middleware/components/event_bus/include
    ../../../middleware/components/connectivity_manager/include
    ../../setup_app/src
)

configure_apps_host_target(setup_wifi_adapter_test)

add_apps_host_test(setup_wifi_adapter_test setup_wifi_adapter_test)

add_executable(settings_wifi_settle_test
    settings_wifi_settle_test.c
    ../../common/src/app_wifi_settle.c
)

target_include_directories(settings_wifi_settle_test PRIVATE
    include
    ../../../middleware/components/event_bus/include
    ../../../middleware/components/connectivity_manager/include
    ../../common/include
)

configure_apps_host_target(settings_wifi_settle_test)

add_apps_host_test(settings_wifi_settle_test settings_wifi_settle_test)

add_executable(settings_wifi_credentials_test
    settings_wifi_credentials_test.c
    ../../common/src/app_wifi_credentials.c
)

target_include_directories(settings_wifi_credentials_test PRIVATE
    include
    ../../common/include
    ../../../app_manager/app_core/include
)

configure_apps_host_target(settings_wifi_credentials_test)

add_apps_host_test(settings_wifi_credentials_test
                   settings_wifi_credentials_test)

add_executable(apps_device_link_window_test
    apps_device_link_window_test.c
)

target_include_directories(apps_device_link_window_test PRIVATE
    include
    ../../common/include
    ../../../middleware/components/device_link_service/include
    ../../../middleware/components/event_bus/include
    ../../../middleware/components/ble_runtime/include
)

configure_apps_host_target(apps_device_link_window_test)
add_apps_host_test(apps_device_link_window_test
                   apps_device_link_window_test)

add_executable(weather_icon_test
    weather_icon_test.c
    ../../common/src/app_weather_ui.c
)

target_include_directories(weather_icon_test PRIVATE
    include
    ../../common/include
    ../../../app_manager/app_core/include
)

configure_apps_host_target(weather_icon_test)
target_compile_options(weather_icon_test PRIVATE
    -ffunction-sections
    -fdata-sections
)
target_link_options(weather_icon_test PRIVATE
    -Wl,--gc-sections
)

add_apps_host_test(weather_icon_test weather_icon_test)

add_executable(weather_alert_text_test
    weather_alert_text_test.c
    ../../weather_app/src/weather_alert_text.c
)

target_include_directories(weather_alert_text_test PRIVATE
    ../../weather_app/src
)

configure_apps_host_target(weather_alert_text_test)
add_apps_host_test(weather_alert_text_test weather_alert_text_test)

add_executable(weather_theme_test
    weather_theme_test.c
    ../../weather_app/src/weather_theme.c
    ../../weather_app/src/weather_background.c
)

target_include_directories(weather_theme_test PRIVATE ../../weather_app/src)

configure_apps_host_target(weather_theme_test)
target_link_libraries(weather_theme_test PRIVATE m)

add_apps_host_test(weather_theme_test weather_theme_test)

add_executable(weather_alerts_test weather_alerts_test.c)
target_include_directories(weather_alerts_test PRIVATE
    include
    ../../common/include
    ../../../middleware/components/weather_service/include
    ../../../middleware/components/event_bus/include
)
configure_apps_host_target(weather_alerts_test)
add_apps_host_test(weather_alerts_test weather_alerts_test)

add_executable(theme_contrast_test
    theme_contrast_test.c
)

target_include_directories(theme_contrast_test PRIVATE
    ../../../app_manager/app_theme/include
)

configure_apps_host_target(theme_contrast_test)
target_link_libraries(theme_contrast_test PRIVATE m)

add_apps_host_test(theme_contrast_test theme_contrast_test)

add_executable(compass_math_test
    compass_math_test.c
    ../../compass_app/src/compass_math.c
)
target_include_directories(compass_math_test PRIVATE ../../compass_app/src)
target_link_libraries(compass_math_test PRIVATE m)
configure_apps_host_target(compass_math_test)
add_apps_host_test(compass_math_test compass_math_test)

add_executable(compass_sweep_test
    compass_sweep_test.c
    ../../compass_app/src/compass_math.c
    ../../compass_app/src/compass_sweep.c
)
target_include_directories(compass_sweep_test PRIVATE ../../compass_app/src)
target_link_libraries(compass_sweep_test PRIVATE m)
configure_apps_host_target(compass_sweep_test)
add_apps_host_test(compass_sweep_test compass_sweep_test)

add_executable(level_math_test
    level_math_test.c
    ../../level_app/src/level_math.c
)

target_include_directories(level_math_test PRIVATE
    ../../level_app/src
)

target_link_libraries(level_math_test PRIVATE m)
configure_apps_host_target(level_math_test)

add_apps_host_test(level_math_test level_math_test)

add_executable(calendar_math_test
    calendar_math_test.c
    ../../calendar_app/src/calendar_math.c
)

target_include_directories(calendar_math_test PRIVATE
    ../../calendar_app/src
)

configure_apps_host_target(calendar_math_test)

add_apps_host_test(calendar_math_test calendar_math_test)

add_executable(music_ui_state_test
    music_ui_state_test.c
    ../../music_app/src/music_ui_state.c
)

target_include_directories(music_ui_state_test PRIVATE
    include
    ../../music_app/src
    ../../../middleware/components/music_service/include
    ../../../middleware/components/event_bus/include
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
)

configure_apps_host_target(music_ui_state_test)
target_link_libraries(music_ui_state_test PRIVATE Threads::Threads)

add_apps_host_test(music_ui_state_test music_ui_state_test)

add_executable(music_lyrics_view_test
    music_lyrics_view_test.c
    ../../music_app/src/music_lyrics_view.c
)

target_include_directories(music_lyrics_view_test PRIVATE
    include
    ../../music_app/src
    ../../../middleware/components/music_service/include
    ../../../middleware/components/event_bus/include
)

configure_apps_host_target(music_lyrics_view_test)

add_apps_host_test(music_lyrics_view_test music_lyrics_view_test)

add_executable(calculator_math_test
    calculator_math_test.c
    ../../calculator_app/src/calculator_math.c
)

target_include_directories(calculator_math_test PRIVATE
    ../../calculator_app/src
)

target_link_libraries(calculator_math_test PRIVATE m)
configure_apps_host_target(calculator_math_test)

add_apps_host_test(calculator_math_test calculator_math_test)

add_executable(flybirds_game_test
    flybirds_game_test.c
    ../../flybirds_app/src/flybirds_game.c
)

target_include_directories(flybirds_game_test PRIVATE
    ../../flybirds_app/src
)

target_link_libraries(flybirds_game_test PRIVATE m)
configure_apps_host_target(flybirds_game_test)

add_apps_host_test(flybirds_game_test flybirds_game_test)

add_executable(flybirds_synth_test
    flybirds_synth_test.c
    ../../flybirds_app/src/flybirds_synth.c
)

target_include_directories(flybirds_synth_test PRIVATE
    ../../flybirds_app/src
)

configure_apps_host_target(flybirds_synth_test)

add_apps_host_test(flybirds_synth_test flybirds_synth_test)

add_executable(flybirds_audio_test
    flybirds_audio_test.c
    ../../flybirds_app/src/flybirds_audio_session.c
)

target_include_directories(flybirds_audio_test PRIVATE
    include
    ../../flybirds_app/src
    ../../../middleware/components/audio_service/include
)

configure_apps_host_target(flybirds_audio_test)

add_apps_host_test(flybirds_audio_test flybirds_audio_test)

add_executable(flybirds_audio_task_test
    flybirds_audio_task_test.c
    fakes/flybirds_freertos_fake.c
    ../../flybirds_app/src/flybirds_audio.c
    ../../flybirds_app/src/flybirds_audio_session.c
    ../../flybirds_app/src/flybirds_synth.c
)

target_include_directories(flybirds_audio_task_test PRIVATE
    include
    fakes
    ../../flybirds_app/src
    ../../../middleware/components/audio_service/include
)

target_link_libraries(flybirds_audio_task_test PRIVATE Threads::Threads)
target_link_options(flybirds_audio_task_test PRIVATE
    -Wl,--wrap=xSemaphoreGive
    -Wl,--wrap=xSemaphoreCreateBinary
    -Wl,--wrap=xTaskCreatePinnedToCore
    -Wl,--wrap=vTaskDelete
)
configure_apps_host_target(flybirds_audio_task_test)

add_apps_host_test(flybirds_audio_task_test flybirds_audio_task_test)

add_executable(app_ui_text_test
    app_ui_text_test.c
    ../../common/src/app_ui_text.c
)

target_include_directories(app_ui_text_test PRIVATE
    include
    ../../common/include
    ../../../app_manager/app_core/include
    ../../../app_manager/app_theme/include
)

target_compile_definitions(app_ui_text_test PRIVATE _GNU_SOURCE)
configure_apps_host_target(app_ui_text_test)

add_apps_host_test(app_ui_text_test app_ui_text_test)

add_executable(clock_ui_format_test
    clock_ui_format_test.c
    ../../clock_app/src/clock_ui_format.c
)

target_include_directories(clock_ui_format_test PRIVATE
    ../../clock_app/src
)

configure_apps_host_target(clock_ui_format_test)
add_apps_host_test(clock_ui_format_test clock_ui_format_test)

add_executable(notes_store_test
    notes_store_test.c
    ../../notes_app/src/notes_store.c
    ../../../middleware/components/app_storage/src/app_storage.c
    ../../../middleware/components/app_storage/tests/host/fakes/freertos_host.c
)

target_include_directories(notes_store_test PRIVATE
    include
    ../../notes_app/src
    ../../../middleware/components/app_storage/include
    ../../../middleware/components/app_storage/tests/host/fakes/include
)

target_compile_definitions(notes_store_test PRIVATE
    _GNU_SOURCE
    _DEFAULT_SOURCE
    _POSIX_C_SOURCE=200809L
)
configure_apps_host_target(notes_store_test)
target_link_libraries(notes_store_test PRIVATE Threads::Threads)

add_apps_host_test(notes_store_test notes_store_test)

add_executable(notes_job_test
    notes_job_test.c
    fakes/flybirds_freertos_fake.c
    ../../notes_app/src/notes_job.c
)

target_include_directories(notes_job_test PRIVATE
    include
    ../../notes_app/src
    fakes
    ../../../middleware/components/chore_service/include
)

target_compile_definitions(notes_job_test PRIVATE _GNU_SOURCE)
target_link_libraries(notes_job_test PRIVATE Threads::Threads)
configure_apps_host_target(notes_job_test)
add_apps_host_test(notes_job_test notes_job_test)
