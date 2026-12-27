#ifndef __RECORDER_APP_INTERNAL_H__
#define __RECORDER_APP_INTERNAL_H__

#include "app_manager.h"
#include "app_image_ids.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "recorder_service.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORDER_PAGE_FILES     "files"
#define RECORDER_PAGE_DETAIL    "detail"

/** @brief Earliest timestamp treated as a calibrated clock (2020-01-01 UTC). */
#define RECORDER_UI_MIN_EPOCH_S 1577836800U

/* Recorder-device palette shared by the library and detail pages. */
#define RECORDER_COLOR_BACKGROUND 0x110D19U
#define RECORDER_COLOR_SURFACE    0x241728U
#define RECORDER_COLOR_SELECTED   0x4B253BU
#define RECORDER_COLOR_PRESSED    0x533653U
#define RECORDER_COLOR_METADATA   0xCEBDD3U
#define RECORDER_COLOR_TEXT       0xFFF0F8U
#define RECORDER_COLOR_ACCENT     0xFFA8C3U

extern const app_ui_palette_t recorder_palette;

extern const app_manager_page_definition_t recorder_root_page_definition;
extern const app_manager_page_definition_t recorder_files_page_definition;
extern const app_manager_page_definition_t recorder_detail_page_definition;

/** @brief Static App-owned provider for the system control-center card. */
extern const app_manager_control_center_card_ops_t
recorder_control_center_card_ops;

/**
 * @brief Allocate one page-lifetime payload from the largest available heap.
 * @param size is the byte count to clear before returning.
 * @return Zeroed memory, or NULL when the allocation fails.
 */
void *recorder_payload_alloc(size_t size);
/**
 * @brief Show or hide a control without disturbing flex layout.
 * @param control is the object to toggle.
 * @param visible shows the object when true.
 */
void recorder_ui_set_visible(lv_obj_t *control, bool visible);
/**
 * @brief Format milliseconds as minutes:seconds.
 * @param milliseconds is the duration to render.
 * @param output receives the text.
 * @param output_size is the output buffer size.
 */
void recorder_ui_format_mmss(uint32_t milliseconds, char *output,
                             size_t output_size);
/**
 * @brief Format a byte count with a binary unit suffix.
 * @param bytes is the file size.
 * @param output receives the text.
 * @param output_size is the output buffer size.
 */
void recorder_ui_format_size(uint64_t bytes, char *output, size_t output_size);
/**
 * @brief Return the recording name without its storage directory.
 * @param file is the selected recording.
 * @return Name borrowed from the recording metadata.
 */
const char *recorder_ui_filename(const recorder_service_file_t *file);
/**
 * @brief Format a recording timestamp for lists and detail rows.
 *
 * Uses the recording date when the volume reports one. The file name
 * identifies the entry in lists if the clock was unavailable.
 *
 * @param file is the metadata to render.
 * @param output receives the text.
 * @param output_size is the output buffer size.
 * @return True when the formatted text is a timestamp.
 */
bool recorder_ui_format_time(const recorder_service_file_t *file, char *output,
                             size_t output_size);
/**
 * @brief Map a service error to text the user can act on.
 * @param error is the last command result.
 * @return Static description.
 */
const char *recorder_ui_error_text(esp_err_t error);
/**
 * @brief Hand the tapped recording to the detail Page.
 * @param file is the metadata captured by the list row.
 */
void recorder_app_select(const recorder_service_file_t *file);
/**
 * @brief Copy the pending selection for a newly mounted detail Page.
 *
 * The selection is App-scope state and survives this call: screen off
 * unmounts the Page and the wake mounts it again, which must still resolve
 * the same recording.
 *
 * @param file receives the metadata.
 * @return ESP_OK, or ESP_ERR_NOT_FOUND when nothing was selected.
 */
esp_err_t recorder_app_copy_selection(recorder_service_file_t *file);
/** @brief Drop the pending selection when the App stops or the file is gone. */
void recorder_app_clear_selection(void);

#endif /* __RECORDER_APP_INTERNAL_H__ */
