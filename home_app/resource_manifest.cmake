function(_mt_home_resources)
    # Export the largest carousel card. Its edges are clipped as the card recedes.
    foreach(header home_artwork.h home_school.h)
        set(home_metrics "${CMAKE_CURRENT_LIST_DIR}/src/${header}")
        if(NOT CMAKE_SCRIPT_MODE_FILE)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${home_metrics}")
        endif()
        file(STRINGS "${home_metrics}" home_defines REGEX "^#define HOME_")
        foreach(line IN LISTS home_defines)
            if(line MATCHES "^#define (HOME_(CARD_TOP|CARD_FOOTER|PIXEL|CARD_PIXEL|TAIL_WIDTH|FISH_COUNT|FISH_WIDTH|FISH_HEIGHT))[ \t]+([0-9]+)")
                set("${CMAKE_MATCH_1}" "${CMAKE_MATCH_3}")
            endif()
        endforeach()
    endforeach()
    math(EXPR home_card_h "${MT_PRODUCT_PANEL_HEIGHT} - ${HOME_CARD_TOP} - ${HOME_CARD_FOOTER}")
    math(EXPR home_card_w "${home_card_h} * ${MT_PRODUCT_PANEL_WIDTH} / ${MT_PRODUCT_PANEL_HEIGHT}")
    math(EXPR home_band_h "(${home_card_w} * 52 + 184) / 368")
    list(APPEND MICROTECH_APP_RESOURCE_RECORDS
        "${CMAKE_CURRENT_LIST_DIR}/assets/icon.svg|home__icon.png|APP_IMAGE_HOME_ICON|72|72|SVG|LAUNCHER"
        "${CMAKE_CURRENT_LIST_DIR}/assets/day.svg|home__day.png|APP_IMAGE_HOME_DAY|368|52|SVG|WIDTH|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/night.svg|home__night.png|APP_IMAGE_HOME_NIGHT|368|52|SVG|WIDTH|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/day.svg|home__day_card.png|APP_IMAGE_HOME_DAY_CARD|${home_card_w}|${home_band_h}|SVG|COVER|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/night.svg|home__night_card.png|APP_IMAGE_HOME_NIGHT_CARD|${home_card_w}|${home_band_h}|SVG|COVER|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/tank.svg|home__tank.png|APP_IMAGE_HOME_TANK|${MT_PRODUCT_PANEL_WIDTH}|${MT_PRODUCT_PANEL_HEIGHT}|SVG|COVER|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/tank.svg|home__tank_card.png|APP_IMAGE_HOME_TANK_CARD|${home_card_w}|${home_card_h}|SVG|COVER|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/lighthouse.svg|home__lighthouse.png|APP_IMAGE_HOME_LIGHTHOUSE|${MT_PRODUCT_PANEL_WIDTH}|${MT_PRODUCT_PANEL_HEIGHT}|SVG|COVER|RGB565"
        "${CMAKE_CURRENT_LIST_DIR}/assets/lighthouse.svg|home__lighthouse_card.png|APP_IMAGE_HOME_LIGHTHOUSE_CARD|${home_card_w}|${home_card_h}|SVG|COVER|RGB565")

    # Keep the simulation in its authored grid. Blit each body and tail at native
    # size, including the reflected orientation, with only a position change.
    math(EXPR last_fish "${HOME_FISH_COUNT} - 1")
    foreach(card 0 1)
        if(card)
            set(unit "${HOME_CARD_PIXEL}")
        else()
            set(unit "${HOME_PIXEL}")
        endif()
        math(EXPR atlas_width "${HOME_FISH_COUNT} * ${HOME_FISH_WIDTH} * ${unit}")
        math(EXPR sprite_height "${HOME_FISH_HEIGHT} * ${unit}")
        math(EXPR tail_width "${HOME_TAIL_WIDTH} * ${unit}")
        math(EXPR body_width "(${HOME_FISH_WIDTH} - ${HOME_TAIL_WIDTH}) * ${unit}")
        foreach(fish RANGE ${last_fish})
            math(EXPR tail_x "${fish} * ${HOME_FISH_WIDTH} * ${unit}")
            math(EXPR body_x "${tail_x} + ${tail_width}")
            foreach(flip 0 1)
                set(stem "home__fish_${fish}_${card}_${flip}")
                set(sprite "${fish}U, ${card}U, ${flip}U")
                list(APPEND MICROTECH_APP_RESOURCE_RECORDS
                    "${CMAKE_CURRENT_LIST_DIR}/assets/fish.svg|${stem}_body.png|APP_IMAGE_HOME_FISH_PART(${sprite}, 0U)|${body_width}|${sprite_height}|SVG|SLICE|${atlas_width},${body_x},${flip}"
                    "${CMAKE_CURRENT_LIST_DIR}/assets/fish.svg|${stem}_tail.png|APP_IMAGE_HOME_FISH_PART(${sprite}, 1U)|${tail_width}|${sprite_height}|SVG|SLICE|${atlas_width},${tail_x},${flip}")
            endforeach()
        endforeach()
    endforeach()
    set(MICROTECH_APP_RESOURCE_RECORDS "${MICROTECH_APP_RESOURCE_RECORDS}" PARENT_SCOPE)
endfunction()

_mt_home_resources()
