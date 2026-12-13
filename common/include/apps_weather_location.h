#ifndef APPS_WEATHER_LOCATION_H
#define APPS_WEATHER_LOCATION_H

#include "weather_service.h"

#include <stdio.h>
#include <string.h>

#define APPS_WEATHER_PLACE_BYTES (WEATHER_SERVICE_CITY_BYTES + WEATHER_SERVICE_DISTRICT_BYTES + 24U)

/** @brief Format the best available place, keeping previous readings explicit. */
static inline void apps_weather_location_format(char *text, size_t size,
        const weather_service_location_t *location, bool previous)
{
    const char *city = location->city;
    const char *district = location->district;
    const char *name = city[0] ? city : district[0] ? district : location->region;
    bool both = city[0] && district[0] && strcmp(city, district) != 0;
    if (!name[0])
    {
        snprintf(text, size, "%s", previous ? "上次位置" : "当前位置");
        return;
    }
    snprintf(text, size, "%s%s%s%s", previous ? "上次 · " : "", name,
             both ? "·" : "", both ? district : "");
}

#endif /* APPS_WEATHER_LOCATION_H */
