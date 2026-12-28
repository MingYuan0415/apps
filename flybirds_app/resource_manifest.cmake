math(EXPR flybirds_ridge_height "(40 * ${MT_PRODUCT_PANEL_WIDTH} + 184) / 368")
math(EXPR flybirds_ridge_left "${MT_PRODUCT_PANEL_WIDTH} / 2")
math(EXPR flybirds_ridge_right "${MT_PRODUCT_PANEL_WIDTH} - ${flybirds_ridge_left}")

list(APPEND MICROTECH_APP_RESOURCE_RECORDS
    "${CMAKE_CURRENT_LIST_DIR}/assets/icon.svg|flybirds__icon.png|APP_IMAGE_FLYBIRDS_ICON|72|72|SVG|LAUNCHER"
    "${CMAKE_CURRENT_LIST_DIR}/assets/glide.svg|flybirds__glide.png|APP_IMAGE_FLYBIRDS_GLIDE|30|24|SVG|FIXED"
    "${CMAKE_CURRENT_LIST_DIR}/assets/lift.svg|flybirds__lift.png|APP_IMAGE_FLYBIRDS_LIFT|30|24|SVG|FIXED"
    "${CMAKE_CURRENT_LIST_DIR}/assets/moon.svg|flybirds__moon.png|APP_IMAGE_FLYBIRDS_MOON|72|72|SVG|FIT"
    "${CMAKE_CURRENT_LIST_DIR}/assets/ridge.svg|flybirds__ridge.png|APP_IMAGE_FLYBIRDS_RIDGE|${flybirds_ridge_left}|${flybirds_ridge_height}|SVG|SLICE|${MT_PRODUCT_PANEL_WIDTH},0,0"
    "${CMAKE_CURRENT_LIST_DIR}/assets/ridge.svg|flybirds__ridge_right.png|APP_IMAGE_FLYBIRDS_RIDGE_RIGHT|${flybirds_ridge_right}|${flybirds_ridge_height}|SVG|SLICE|${MT_PRODUCT_PANEL_WIDTH},${flybirds_ridge_left},0")
