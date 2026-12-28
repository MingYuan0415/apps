# QQ Music App resource records. The App icon is exported at the launcher's
# 72-unit design size; transport and state glyphs use the shared 24-grid ink style.
list(APPEND MICROTECH_APP_RESOURCE_RECORDS
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_app.svg|music_app.png|APP_IMAGE_MUSIC_ICON|72|72|SVG|LAUNCHER|28,32,36,48,60,64"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_prev.svg|music_prev.png|APP_IMAGE_MUSIC_PREV|40|40|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_play.svg|music_play.png|APP_IMAGE_MUSIC_PLAY|48|48|SVG|FIT|24,32"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_pause.svg|music_pause.png|APP_IMAGE_MUSIC_PAUSE|48|48|SVG|FIT|32"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_next.svg|music_next.png|APP_IMAGE_MUSIC_NEXT|40|40|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_stop.svg|music_stop.png|APP_IMAGE_MUSIC_STOP|28|28|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_back.svg|music_back.png|APP_IMAGE_MUSIC_BACK|24|24|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_menu.svg|music_menu.png|APP_IMAGE_MUSIC_MENU|28|28|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_queue.svg|music_queue.png|APP_IMAGE_MUSIC_QUEUE|28|28|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_lyrics.svg|music_lyrics.png|APP_IMAGE_MUSIC_LYRICS|24|24|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_heart.svg|music_heart.png|APP_IMAGE_MUSIC_HEART|28|28|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_radio.svg|music_radio.png|APP_IMAGE_MUSIC_RADIO|28|28|SVG|FIT|40"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_daily.svg|music_daily.png|APP_IMAGE_MUSIC_DAILY|28|28|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_playlist.svg|music_playlist.png|APP_IMAGE_MUSIC_PLAYLIST|28|28|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_shuffle.svg|music_shuffle.png|APP_IMAGE_MUSIC_SHUFFLE|24|24|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_repeat_one.svg|music_repeat_one.png|APP_IMAGE_MUSIC_REPEAT_ONE|24|24|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/music_sequential.svg|music_sequential.png|APP_IMAGE_MUSIC_SEQUENTIAL|24|24|SVG|FIT")
