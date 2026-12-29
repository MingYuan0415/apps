/**
 * @brief Product semantic identities for application-owned images.
 */

#ifndef __APP_IMAGE_IDS_H__
#define __APP_IMAGE_IDS_H__

#include "app_manager_ids.h"

#define APP_IMAGE_WEATHER_APP                 0x5700U

#define APP_IMAGE_WEATHER_CLEAR_DAY_MAIN      0x5710U
#define APP_IMAGE_WEATHER_CLEAR_NIGHT_MAIN    0x5711U
#define APP_IMAGE_WEATHER_PARTLY_DAY_MAIN     0x5712U
#define APP_IMAGE_WEATHER_PARTLY_NIGHT_MAIN   0x5713U
#define APP_IMAGE_WEATHER_CLOUDY_MAIN         0x5714U
#define APP_IMAGE_WEATHER_OVERCAST_MAIN       0x5715U
#define APP_IMAGE_WEATHER_DRIZZLE_MAIN        0x5716U
#define APP_IMAGE_WEATHER_RAIN_MAIN           0x5717U
#define APP_IMAGE_WEATHER_HEAVY_RAIN_MAIN     0x5718U
#define APP_IMAGE_WEATHER_THUNDER_MAIN        0x5719U
#define APP_IMAGE_WEATHER_HAIL_MAIN           0x571AU
#define APP_IMAGE_WEATHER_FREEZING_RAIN_MAIN  0x571BU
#define APP_IMAGE_WEATHER_SNOW_MAIN           0x571CU
#define APP_IMAGE_WEATHER_HEAVY_SNOW_MAIN     0x571DU
#define APP_IMAGE_WEATHER_SLEET_MAIN          0x571EU
#define APP_IMAGE_WEATHER_FOG_MAIN            0x571FU
#define APP_IMAGE_WEATHER_HAZE_MAIN           0x5720U
#define APP_IMAGE_WEATHER_HOT_MAIN            0x5721U
#define APP_IMAGE_WEATHER_COLD_MAIN           0x5722U
#define APP_IMAGE_WEATHER_UNKNOWN_MAIN        0x5723U

#define APP_IMAGE_WEATHER_CLEAR_DAY_SMALL     0x5740U
#define APP_IMAGE_WEATHER_CLEAR_NIGHT_SMALL   0x5741U
#define APP_IMAGE_WEATHER_PARTLY_DAY_SMALL    0x5742U
#define APP_IMAGE_WEATHER_PARTLY_NIGHT_SMALL  0x5743U
#define APP_IMAGE_WEATHER_CLOUDY_SMALL        0x5744U
#define APP_IMAGE_WEATHER_OVERCAST_SMALL      0x5745U
#define APP_IMAGE_WEATHER_DRIZZLE_SMALL       0x5746U
#define APP_IMAGE_WEATHER_RAIN_SMALL          0x5747U
#define APP_IMAGE_WEATHER_HEAVY_RAIN_SMALL    0x5748U
#define APP_IMAGE_WEATHER_THUNDER_SMALL       0x5749U
#define APP_IMAGE_WEATHER_HAIL_SMALL          0x574AU
#define APP_IMAGE_WEATHER_FREEZING_RAIN_SMALL 0x574BU
#define APP_IMAGE_WEATHER_SNOW_SMALL           0x574CU
#define APP_IMAGE_WEATHER_HEAVY_SNOW_SMALL    0x574DU
#define APP_IMAGE_WEATHER_SLEET_SMALL         0x574EU
#define APP_IMAGE_WEATHER_FOG_SMALL           0x574FU
#define APP_IMAGE_WEATHER_HAZE_SMALL          0x5750U
#define APP_IMAGE_WEATHER_HOT_SMALL           0x5751U
#define APP_IMAGE_WEATHER_COLD_SMALL          0x5752U
#define APP_IMAGE_WEATHER_UNKNOWN_SMALL       0x5753U

#define APP_IMAGE_HOME_ICON                   0x5760U

#define APP_IMAGE_MENU_ICON                   0x5761U
#define APP_IMAGE_SETTINGS_ICON               0x5762U
#define APP_IMAGE_SETUP_ICON                  0x5763U
#define APP_IMAGE_CLOCK_ICON                  0x5764U
#define APP_IMAGE_RECORDER_ICON               0x5765U
#define APP_IMAGE_LEVEL_ICON                  0x5766U
#define APP_IMAGE_DIAGNOSTICS_ICON            0x5767U
#define APP_IMAGE_CALENDAR_ICON               0x5768U
#define APP_IMAGE_CALCULATOR_ICON             0x5769U
#define APP_IMAGE_FILES_ICON                  0x576AU
#define APP_IMAGE_FLYBIRDS_ICON               0x576BU
#define APP_IMAGE_MUSIC_ICON                   0x576CU
#define APP_IMAGE_NOTES_ICON                   0x576DU
#define APP_IMAGE_CAMERA_ICON                  0x576EU
#define APP_IMAGE_ALBUM_ICON                   0x576FU
#define APP_IMAGE_COMPASS_ICON                 0x57F0U

/* Home artwork. The retired card glyphs occupied 0x5770 through 0x5776. */
#define APP_IMAGE_HOME_DAY                    0x5777U
#define APP_IMAGE_HOME_NIGHT                  0x5778U
#define APP_IMAGE_HOME_TANK                   0x5779U
#define APP_IMAGE_HOME_FISH                   0x577AU
#define APP_IMAGE_HOME_LIGHTHOUSE             0x577BU
#define APP_IMAGE_HOME_DAY_CARD               0x577CU
#define APP_IMAGE_HOME_NIGHT_CARD             0x577DU
#define APP_IMAGE_HOME_LIGHTHOUSE_CARD        0x577EU
#define APP_IMAGE_HOME_TANK_CARD              0x577FU

/* Two native sizes, both directions and independent body/tail artwork. */
#define APP_IMAGE_HOME_FISH_PART(index, card, flip, tail) \
    APP_MANAGER_IMAGE_VARIANT(APP_IMAGE_HOME_FISH, 8U * (index) + 4U * (card) + 2U * (flip) + (tail))

/* Shared app_ui glyph set: 0x5780-0x57BF reserved for common-owned assets.
 * Baked in the neutral INK color and recolored at runtime. */
#define APP_IMAGE_UI_REFRESH                  0x5780U
#define APP_IMAGE_UI_CLOSE                    APP_MANAGER_IMAGE_UI_CLOSE
#define APP_IMAGE_UI_CHECK                    0x5782U
#define APP_IMAGE_UI_TRASH                    APP_MANAGER_IMAGE_UI_TRASH
#define APP_IMAGE_UI_LOOP                     0x5784U
#define APP_IMAGE_UI_VOLUME                   APP_MANAGER_IMAGE_UI_VOLUME
#define APP_IMAGE_UI_PLUS                     0x5786U
#define APP_IMAGE_UI_BLUETOOTH                APP_MANAGER_IMAGE_UI_BLUETOOTH
#define APP_IMAGE_UI_WIFI                     APP_MANAGER_IMAGE_UI_WIFI
#define APP_IMAGE_UI_CLOCK                    0x5789U
#define APP_IMAGE_UI_BRIGHTNESS               APP_MANAGER_IMAGE_UI_BRIGHTNESS
#define APP_IMAGE_UI_POWER                    APP_MANAGER_IMAGE_UI_POWER
#define APP_IMAGE_UI_STANDBY                  APP_MANAGER_IMAGE_UI_STANDBY
#define APP_IMAGE_UI_CHEVRON_RIGHT            0x578DU
#define APP_IMAGE_UI_FOLDER                   0x578EU
#define APP_IMAGE_UI_FILE                     0x578FU
#define APP_IMAGE_UI_MORE                     0x5790U
#define APP_IMAGE_UI_PIN                      0x5791U
#define APP_IMAGE_UI_BACK                     APP_MANAGER_IMAGE_UI_BACK
#define APP_IMAGE_UI_FORWARD                  0x5793U
#define APP_IMAGE_UI_PLAY                     0x5794U
#define APP_IMAGE_UI_PAUSE                    0x5795U
#define APP_IMAGE_UI_STOP                     0x5796U
#define APP_IMAGE_UI_RECORD                   0x5797U
#define APP_IMAGE_UI_EDIT                     0x5798U
#define APP_IMAGE_UI_SELECT                   0x5799U
#define APP_IMAGE_UI_CHEVRON_LEFT             0x579AU
#define APP_IMAGE_UI_UP                       0x579BU
#define APP_IMAGE_UI_EYE_OPEN                 0x579CU
#define APP_IMAGE_UI_EYE_CLOSE                0x579DU
#define APP_IMAGE_UI_HOME                     0x579EU
#define APP_IMAGE_UI_MUTE                     APP_MANAGER_IMAGE_UI_MUTE
#define APP_IMAGE_UI_LAP                      0x57A0U

/* Music playback and navigation glyphs: 0x57C0-0x57CF reserved for
 * music_app-owned controls. Baked in neutral INK and recolored at runtime. */
#define APP_IMAGE_MUSIC_PREV                  0x57C0U
#define APP_IMAGE_MUSIC_PLAY                  0x57C1U
#define APP_IMAGE_MUSIC_PAUSE                 0x57C2U
#define APP_IMAGE_MUSIC_NEXT                  0x57C3U
#define APP_IMAGE_MUSIC_STOP                  0x57C4U
#define APP_IMAGE_MUSIC_BACK                  0x57C5U
#define APP_IMAGE_MUSIC_MENU                  0x57C6U
#define APP_IMAGE_MUSIC_QUEUE                 0x57C7U
#define APP_IMAGE_MUSIC_LYRICS                0x57C8U
#define APP_IMAGE_MUSIC_HEART                 0x57C9U
#define APP_IMAGE_MUSIC_RADIO                 0x57CAU
#define APP_IMAGE_MUSIC_DAILY                 0x57CBU
#define APP_IMAGE_MUSIC_PLAYLIST              0x57CCU
#define APP_IMAGE_MUSIC_SHUFFLE               0x57CDU
#define APP_IMAGE_MUSIC_REPEAT_ONE            0x57CEU
#define APP_IMAGE_MUSIC_SEQUENTIAL            0x57CFU

#define APP_IMAGE_FLYBIRDS_GLIDE              0x57E0U
#define APP_IMAGE_FLYBIRDS_LIFT               0x57E1U
#define APP_IMAGE_FLYBIRDS_MOON               0x57E2U
#define APP_IMAGE_FLYBIRDS_RIDGE              0x57E3U
#define APP_IMAGE_FLYBIRDS_RIDGE_RIGHT        0x57E4U

#endif /* __APP_IMAGE_IDS_H__ */
