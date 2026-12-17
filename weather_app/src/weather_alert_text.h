#ifndef __WEATHER_ALERT_TEXT_H__
#define __WEATHER_ALERT_TEXT_H__

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Return the Chinese display text for an API alert severity.
 *
 * English API vocabulary (for example "Unknown", "Minor", "Moderate",
 * "Severe", "Extreme") is matched case-insensitively and mapped to canonical
 * Chinese text. Chinese or other non-ASCII values are returned unchanged so a
 * localized API response is never remapped. Unrecognized ASCII values fall
 * back to the Chinese unknown label.
 *
 * @param severity is the API severity string, possibly NULL or empty.
 * @return Static Chinese text, or @p severity for non-ASCII input; never NULL.
 */
const char *weather_alert_severity_text(const char *severity);

/**
 * @brief Return the Chinese display text for an API alert status.
 *
 * English API states (for example "active", "update", "cancel") are matched
 * case-insensitively and mapped to canonical Chinese text. Chinese or other
 * non-ASCII values (for example "预警中" or "解除") are returned unchanged.
 * Unrecognized ASCII values fall back to the Chinese unknown label.
 *
 * @param status is the API status string, possibly NULL or empty.
 * @return Static Chinese text, or @p status for non-ASCII input; never NULL.
 */
const char *weather_alert_status_text(const char *status);

/**
 * @brief Return the Chinese display text for an API alert type name.
 *
 * Known English warning types are matched case-insensitively and mapped to
 * Chinese. Chinese or other non-ASCII names are returned unchanged. Other
 * unrecognized values are preserved; NULL or empty input displays "--".
 *
 * @param type_name is the API type name, possibly NULL or empty.
 * @return Static Chinese text, @p type_name when preserved, or "--".
 */
const char *weather_alert_type_text(const char *type_name);

#ifdef __cplusplus
}
#endif

#endif /* __WEATHER_ALERT_TEXT_H__ */
