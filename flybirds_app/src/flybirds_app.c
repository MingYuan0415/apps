#define DBG_TAG "flybirds_app"
#include "mt_log.h"

#include "app_image_ids.h"
#include "app_manager.h"
#include "app_ui.h"
#include "app_ui_theme.h"
#include "chore_service.h"
#include "flybirds_app_persistence.h"
#include "flybirds_audio.h"
#include "flybirds_game.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLYBIRDS_TICK_PLAYING_MS   33U
#define FLYBIRDS_TICK_IDLE_MS      200U
#define FLYBIRDS_AUDIO_RETRY_MS    2000U
#define FLYBIRDS_OVER_SFX_DELAY_MS 420U
#define FLYBIRDS_CARD_FADE_MS      140U
#define FLYBIRDS_HUD_HEIGHT        60
#define FLYBIRDS_SKY               0x171D51
#define FLYBIRDS_HIGHLIGHT         0xFFDA56
#define FLYBIRDS_MIST              0xC8D6FF
#define FLYBIRDS_INK               0xFAFBFF

static const app_ui_palette_t s_flybirds_palette =
{
    .background = FLYBIRDS_SKY,
    .surface = 0x34427F,
    .sheet = 0x252C60,
    .pressed = 0x5266AF,
    .ink = FLYBIRDS_INK,
    .muted = FLYBIRDS_MIST,
    .accent = FLYBIRDS_HIGHLIGHT,
};

typedef struct flybirds_page_state
{
    lv_obj_t *root;
    flybirds_game_t game;
    lv_obj_t *field;
    int32_t ridge_height;
    lv_obj_t *bird;
    const lv_image_dsc_t *glide;
    const lv_image_dsc_t *lift;
    lv_obj_t *pipes[FLYBIRDS_PIPE_COUNT][2];
    lv_obj_t *hud;
    lv_obj_t *score;
    lv_obj_t *best;
    lv_obj_t *sound_button;
    lv_obj_t *pause_button;
    lv_obj_t *ready;
    lv_obj_t *result;
    lv_obj_t *over_score;
    lv_obj_t *over_best;
    lv_obj_t *outcome;
    lv_obj_t *sheet;
    lv_timer_t *timer;
    uint32_t last_step;
    uint32_t over_at;
    uint32_t audio_retry_at;
    bool lifted;
    bool over_sfx_pending;
    bool audio_silent;
} flybirds_page_state_t;

_Static_assert(sizeof(flybirds_page_state_t) <= APP_MANAGER_PAGE_STATE_BYTES,
               "Flybirds page state exceeds lifecycle arena slot");

static flybirds_preferences_t s_preferences;
static bool s_preferences_loaded;

static void _flybirds_launch_clicked(lv_event_t *event);

static void _flybirds_save_job(const chore_service_cancel_token_t *cancel,
                               void *argument)
{
    if (chore_service_cancel_pending(cancel))
    {
        return;
    }
    const esp_err_t result = flybirds_app_persistence_save(argument);
    if (result != ESP_OK)
    {
        LOG_W("preference save failed: %s", esp_err_to_name(result));
    }
}

static void _flybirds_save_submit(void)
{
    flybirds_preferences_t *snapshot = malloc(sizeof(*snapshot));
    if (snapshot == NULL)
    {
        LOG_W("preference save skipped: no memory");
        return;
    }
    *snapshot = s_preferences;
    const chore_service_job_t chore =
    {
        .run = _flybirds_save_job,
        .release = free,
        .arg = snapshot,
    };
    chore_service_handle_t handle;
    if (chore_service_submit(&chore, &handle) != ESP_OK)
    {
        free(snapshot);
        LOG_W("preference job rejected");
    }
}

static lv_obj_t *_flybirds_box(lv_obj_t *parent, int32_t width, int32_t height)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, width, height);
    app_ui_make_passive(box, false);
    return box;
}

static lv_obj_t *_flybirds_block(lv_obj_t *parent, int32_t width, int32_t height,
                                 uint32_t color)
{
    lv_obj_t *block = _flybirds_box(parent, width, height);
    lv_obj_set_style_bg_color(block, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
    return block;
}

static lv_obj_t *_flybirds_label(lv_obj_t *parent, const char *text,
                                 app_theme_font_id_t font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, app_ui_font(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *_flybirds_button(lv_obj_t *parent, uint32_t image_id, const char *symbol,
                                  int32_t size, bool primary, lv_event_cb_t callback,
                                  flybirds_page_state_t *state)
{
    lv_obj_t *button = app_ui_icon_button_create(parent, image_id, symbol, size,
        APP_UI_BUTTON_SECONDARY, callback, state);
    lv_obj_set_style_bg_color(button, lv_color_hex(primary ? FLYBIRDS_HIGHLIGHT : 0x384A8A), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(primary ? 0xFFA44E : 0x526CC1), LV_STATE_PRESSED);
    app_ui_icon_button_set_color(button, primary ? FLYBIRDS_SKY : FLYBIRDS_INK);
    return button;
}

static void _flybirds_build_ridge(flybirds_page_state_t *state)
{
    const lv_image_dsc_t *parts[2] = {0};
    if (app_manager_get_image(APP_IMAGE_FLYBIRDS_RIDGE, &parts[0]) != ESP_OK ||
            app_manager_get_image(APP_IMAGE_FLYBIRDS_RIDGE_RIGHT, &parts[1]) != ESP_OK)
    {
        return;
    }
    state->ridge_height = parts[0]->header.h;
    for (unsigned index = 0; index < 2U; ++index)
    {
        lv_obj_t *image = lv_image_create(state->field);
        lv_image_set_src(image, parts[index]);
        lv_obj_align(image, LV_ALIGN_BOTTOM_LEFT, index == 0 ? 0 : parts[0]->header.w,
                     -FLYBIRDS_GROUND_HEIGHT);
        app_ui_make_passive(image, false);
    }
}

static void _flybirds_landscape(flybirds_page_state_t *state)
{
    lv_obj_t *field = state->field;
    const int32_t ground = flybirds_game_play_height(&state->game);
    const int32_t width = state->game.field_width;
    const lv_image_dsc_t *image = NULL;
    if (app_manager_get_image(APP_IMAGE_FLYBIRDS_MOON, &image) == ESP_OK)
    {
        lv_obj_t *moon = lv_image_create(field);
        lv_image_set_src(moon, image);
        lv_obj_set_pos(moon, width / 3 - (int32_t)image->header.w / 2, 14);
        app_ui_make_passive(moon, false);
    }
    static const uint8_t stars[][2] =
    {
        {7, 14}, {53, 7}, {32, 28}, {66, 15}, {71, 30}, {95, 22},
        {17, 37}, {7, 60}, {57, 78}, {21, 85}, {66, 87}, {96, 77},
    };
    for (size_t index = 0U; index < sizeof(stars) / sizeof(stars[0]); ++index)
    {
        const int32_t size = index % 3U == 0U ? 4 : 2;
        lv_obj_t *star = _flybirds_block(field, size, size, index % 3U == 0U ? 0xFFB88B : FLYBIRDS_MIST);
        lv_obj_set_style_radius(star, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_pos(star, width * stars[index][0] / 100, ground * stars[index][1] / 100);
    }
    state->ridge_height = 0;
    _flybirds_build_ridge(state);
    lv_obj_t *base = _flybirds_block(field, LV_PCT(100), FLYBIRDS_GROUND_HEIGHT,
                                     0x111D45);
    lv_obj_set_y(base, ground);
    (void)_flybirds_block(base, LV_PCT(100), 2, 0xB39AF4);
}

static lv_obj_t *_flybirds_gate(lv_obj_t *field, bool upper)
{
    lv_obj_t *gate = _flybirds_block(field, FLYBIRDS_PIPE_WIDTH, 1, 0x31559D);
    lv_obj_set_style_border_width(gate, 2, 0);
    lv_obj_set_style_border_color(gate, lv_color_hex(0x709EE0), 0);
    lv_obj_t *inlay = _flybirds_block(gate, 8, LV_PCT(100), 0x4A79C7);
    lv_obj_set_x(inlay, 5);
    lv_obj_t *shade = _flybirds_block(gate, 12, LV_PCT(100), 0x273F83);
    lv_obj_set_align(shade, LV_ALIGN_RIGHT_MID);
    const lv_align_t edge = upper ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_TOP_MID;
    lv_obj_t *cap = _flybirds_block(gate, LV_PCT(100), 13, 0x638EDB);
    lv_obj_set_align(cap, edge);
    lv_obj_t *lip = _flybirds_block(cap, LV_PCT(100), 5, 0x62F3E3);
    lv_obj_set_align(lip, edge);
    return gate;
}

static void _flybirds_build_bird(flybirds_page_state_t *state)
{
    if (app_manager_get_image(APP_IMAGE_FLYBIRDS_GLIDE, &state->glide) == ESP_OK &&
            app_manager_get_image(APP_IMAGE_FLYBIRDS_LIFT, &state->lift) == ESP_OK)
    {
        state->bird = lv_image_create(state->field);
        lv_image_set_src(state->bird, state->glide);
        app_ui_make_passive(state->bird, false);
    }
    else
    {
        state->bird = _flybirds_block(state->field, FLYBIRDS_BIRD_WIDTH,
                                      FLYBIRDS_BIRD_HEIGHT, FLYBIRDS_HIGHLIGHT);
        lv_obj_set_style_radius(state->bird, LV_RADIUS_CIRCLE, 0);
        lv_obj_t *eye = _flybirds_block(state->bird, 4, 4, FLYBIRDS_SKY);
        lv_obj_set_pos(eye, 20, 6);
    }
    lv_obj_set_x(state->bird, FLYBIRDS_BIRD_X);
}

static void _flybirds_pose(flybirds_page_state_t *state, bool lift)
{
    if (state->lift != NULL && lift != state->lifted)
    {
        state->lifted = lift;
        lv_image_set_src(state->bird, lift ? state->lift : state->glide);
    }
}

static void _flybirds_render_field(flybirds_page_state_t *state)
{
    const flybirds_game_t *game = &state->game;
    lv_obj_set_y(state->bird, (int32_t)game->bird_y);
    _flybirds_pose(state, game->bird_velocity < 0.0F);
    for (size_t index = 0U; index < FLYBIRDS_PIPE_COUNT; ++index)
    {
        const flybirds_pipe_t *pipe = &game->pipes[index];
        lv_obj_t *upper = state->pipes[index][0];
        lv_obj_t *lower = state->pipes[index][1];
        const int32_t left = (int32_t)pipe->x;
        const int32_t bottom = (int32_t)flybirds_pipe_gap_bottom(pipe);
        lv_obj_set_x(upper, left);
        lv_obj_set_height(upper, (int32_t)flybirds_pipe_gap_top(pipe));
        lv_obj_set_pos(lower, left, bottom);
        lv_obj_set_height(lower, flybirds_game_play_height(game) - bottom);
    }
}

static void _flybirds_build_ready(flybirds_page_state_t *state)
{
    const int32_t route_end = (int32_t)state->game.pipes[0].x;
    const int32_t center = (int32_t)state->game.pipes[0].gap_center;
    const int32_t start = FLYBIRDS_BIRD_X + FLYBIRDS_BIRD_WIDTH;
    state->ready = _flybirds_box(state->field, route_end, LV_PCT(100));
    static const uint8_t arc[] = {10, 18, 23, 24, 21, 14, 4};
    for (size_t index = 0U; index < sizeof(arc); ++index)
    {
        const int32_t left = start + (route_end - start) * (int32_t)(index + 1U) / 8;
        lv_obj_t *dot = _flybirds_block(state->ready, 4, 4, FLYBIRDS_HIGHLIGHT);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_pos(dot, left - 2, center - arc[index]);
    }
    lv_obj_t *play = _flybirds_button(state->ready, APP_IMAGE_UI_PLAY, LV_SYMBOL_PLAY,
                                      72, true, _flybirds_launch_clicked, state);
    lv_obj_align(play, LV_ALIGN_CENTER, 0, center / 3);
}

static void _flybirds_set_value(lv_obj_t *label, const char *prefix, uint16_t score)
{
    char text[24];
    (void)snprintf(text, sizeof(text), "%s%u", prefix, (unsigned)score);
    app_ui_label_set_text_if(label, text);
}

static void _flybirds_opa_animation(void *object, int32_t value)
{
    lv_obj_set_style_opa(object, (lv_opa_t)value, 0);
}

static void _flybirds_enter_over(flybirds_page_state_t *state, uint32_t now)
{
    const uint16_t score = state->game.score;
    const bool record = score > s_preferences.best_score;
    if (record)
    {
        s_preferences.best_score = score;
        _flybirds_save_submit();
    }
    const bool landed = state->game.bird_y + FLYBIRDS_BIRD_HEIGHT >=
                        flybirds_game_play_height(&state->game);
    app_ui_label_set_text_if(state->outcome, record ? "新纪录" :
                             (landed ? "落地了" : "撞上石柱了"));
    lv_obj_set_style_text_color(state->outcome,
                                lv_color_hex(record ? FLYBIRDS_HIGHLIGHT : FLYBIRDS_INK), 0);
    _flybirds_set_value(state->over_score, "", score);
    _flybirds_set_value(state->over_best, "最高 ", s_preferences.best_score);
    lv_obj_set_hidden(state->hud, true);
    lv_obj_set_hidden(state->pause_button, true);
    lv_obj_set_hidden(state->sound_button, false);
    lv_obj_set_hidden(state->result, false);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, state->result);
    lv_anim_set_values(&animation, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_duration(&animation, FLYBIRDS_CARD_FADE_MS);
    lv_anim_set_exec_cb(&animation, _flybirds_opa_animation);
    (void)lv_anim_start(&animation);

    state->over_at = now;
    state->over_sfx_pending = true;
    flybirds_audio_trigger(FLYBIRDS_SFX_HIT);
    lv_timer_set_period(state->timer, FLYBIRDS_TICK_IDLE_MS);
}

static void _flybirds_audio_open(flybirds_page_state_t *state)
{
    const esp_err_t result = flybirds_audio_open(s_preferences.music, s_preferences.sfx);
    state->audio_silent = result != ESP_OK;
    if (state->audio_silent)
    {
        state->audio_retry_at = lv_tick_get() + FLYBIRDS_AUDIO_RETRY_MS;
    }
}

static void _flybirds_tick(lv_timer_t *timer)
{
    flybirds_page_state_t *state = lv_timer_get_user_data(timer);
    const uint32_t now = lv_tick_get();
    if (!state->audio_silent && !flybirds_audio_is_open())
    {
        state->audio_silent = true;
        state->audio_retry_at = now + FLYBIRDS_AUDIO_RETRY_MS;
        LOG_W("audio stream stopped; retrying");
    }
    if (state->audio_silent && (int32_t)(now - state->audio_retry_at) >= 0)
    {
        _flybirds_audio_open(state);
    }
    if (state->over_sfx_pending && now - state->over_at >= FLYBIRDS_OVER_SFX_DELAY_MS)
    {
        state->over_sfx_pending = false;
        flybirds_audio_trigger(FLYBIRDS_SFX_OVER);
    }
    if (state->sheet != NULL || state->game.phase != FLYBIRDS_PHASE_PLAYING)
    {
        return;
    }
    flybirds_game_step(&state->game, now - state->last_step);
    state->last_step = now;
    _flybirds_render_field(state);
    if (flybirds_game_take_scored(&state->game))
    {
        _flybirds_set_value(state->score, "", state->game.score);
        flybirds_audio_trigger(FLYBIRDS_SFX_SCORE);
    }
    if (flybirds_game_take_died(&state->game))
    {
        _flybirds_enter_over(state, now);
    }
}

static void _flybirds_flap(flybirds_page_state_t *state)
{
    flybirds_game_flap(&state->game);
    _flybirds_pose(state, true);
    flybirds_audio_trigger(FLYBIRDS_SFX_FLAP);
}

static void _flybirds_launch(flybirds_page_state_t *state)
{
    state->over_sfx_pending = false;
    state->last_step = lv_tick_get();
    lv_obj_set_hidden(state->ready, true);
    lv_obj_set_hidden(state->result, true);
    lv_obj_set_hidden(state->best, true);
    lv_obj_set_hidden(state->sound_button, true);
    lv_obj_set_hidden(state->pause_button, false);
    lv_obj_set_hidden(state->hud, false);
    _flybirds_set_value(state->score, "", 0U);
    flybirds_game_start(&state->game);
    _flybirds_flap(state);
    _flybirds_render_field(state);
    lv_timer_set_period(state->timer, FLYBIRDS_TICK_PLAYING_MS);
}

static void _flybirds_field_pressed(lv_event_t *event)
{
    flybirds_page_state_t *state = lv_event_get_user_data(event);
    if (state->game.phase == FLYBIRDS_PHASE_READY)
    {
        _flybirds_launch(state);
    }
    else if (state->game.phase == FLYBIRDS_PHASE_PLAYING && state->sheet == NULL)
    {
        _flybirds_flap(state);
    }
}

static void _flybirds_launch_clicked(lv_event_t *event)
{
    _flybirds_launch(lv_event_get_user_data(event));
}

static void _flybirds_home_clicked(lv_event_t *event)
{
    (void)event;
    app_ui_request_run(APP_MANAGER_ID_HOME);
}

static void _flybirds_resume_clicked(lv_event_t *event)
{
    flybirds_page_state_t *state = lv_event_get_user_data(event);
    app_ui_sheet_dismiss(state->sheet);
    state->sheet = NULL;
    state->last_step = lv_tick_get();
    if (state->game.phase == FLYBIRDS_PHASE_PLAYING)
    {
        lv_timer_set_period(state->timer, FLYBIRDS_TICK_PLAYING_MS);
    }
}

static void _flybirds_sound_changed(lv_event_t *event)
{
    bool *setting = lv_event_get_user_data(event);
    *setting = lv_obj_has_state(lv_event_get_target_obj(event), LV_STATE_CHECKED);
    if (setting == &s_preferences.music)
    {
        flybirds_audio_set_music(*setting);
    }
    else
    {
        flybirds_audio_set_sfx(*setting);
    }
    _flybirds_save_submit();
}

static void _flybirds_sound_switch(lv_obj_t *group, const char *title, bool *setting)
{
    lv_obj_t *toggle = NULL;
    (void)app_ui_group_add_switch(group, title, NULL, _flybirds_sound_changed, setting, &toggle);
    if (toggle != NULL)
    {
        if (*setting)
        {
            lv_obj_add_state(toggle, LV_STATE_CHECKED);
        }
    }
}

static void _flybirds_options_clicked(lv_event_t *event)
{
    flybirds_page_state_t *state = lv_event_get_user_data(event);
    const bool playing = state->game.phase == FLYBIRDS_PHASE_PLAYING;
    state->sheet = app_ui_sheet_open(state->root, playing ? "已暂停" : "声音设置", NULL);
    if (state->sheet == NULL)
    {
        return;
    }
    lv_timer_set_period(state->timer, FLYBIRDS_TICK_IDLE_MS);
    lv_obj_t *panel = app_ui_sheet_panel(state->sheet);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x252C60), 0);
    lv_obj_set_scrollable(panel, false);
    lv_obj_set_scroll_dir(panel, LV_DIR_NONE);
    lv_obj_t *group = app_ui_group_create(panel);
    lv_obj_set_style_bg_color(group, lv_color_hex(FLYBIRDS_SKY), 0);
    _flybirds_sound_switch(group, "背景音乐", &s_preferences.music);
    _flybirds_sound_switch(group, "音效", &s_preferences.sfx);
    lv_obj_t *row = app_ui_button_row_create(panel, APP_UI_BUTTON_HEIGHT);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, APP_UI_BUTTON_HEIGHT, 0);
    (void)_flybirds_button(row, APP_IMAGE_UI_HOME, LV_SYMBOL_HOME, APP_UI_BUTTON_HEIGHT,
                           false, _flybirds_home_clicked, state);
    (void)_flybirds_button(row, playing ? APP_IMAGE_UI_PLAY : APP_IMAGE_UI_CHECK,
                           playing ? LV_SYMBOL_PLAY : LV_SYMBOL_OK, APP_UI_BUTTON_HEIGHT,
                           true, _flybirds_resume_clicked, state);
}

static void _flybirds_build_header(flybirds_page_state_t *state)
{
    const int32_t safe_top = app_ui_safe_edge(APP_UI_SAFE_TOP, 0);
    lv_obj_t *header = _flybirds_box(state->root, LV_PCT(100), FLYBIRDS_HUD_HEIGHT + safe_top);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(header, APP_UI_PAGE_MARGIN, 0);
    lv_obj_set_style_pad_top(header, safe_top, 0);
    app_ui_apply_safe_padding(header, true, false, false);
    lv_obj_set_style_pad_column(header, APP_UI_GAP_TIGHT, 0);
    (void)app_ui_back_create(header, FLYBIRDS_INK);
    lv_obj_t *scoreboard = _flybirds_box(header, 0, LV_PCT(100));
    lv_obj_set_flex_grow(scoreboard, 1);
    state->sound_button = _flybirds_button(header, APP_IMAGE_UI_VOLUME, LV_SYMBOL_VOLUME_MAX,
                                           52, false, _flybirds_options_clicked, state);
    state->pause_button = _flybirds_button(header, APP_IMAGE_UI_PAUSE, LV_SYMBOL_PAUSE,
                                           52, false, _flybirds_options_clicked, state);
    lv_obj_set_hidden(state->pause_button, true);
    state->best = _flybirds_label(scoreboard, "", APP_THEME_FONT_BODY, FLYBIRDS_HIGHLIGHT);
    lv_obj_align(state->best, LV_ALIGN_LEFT_MID, 0, 0);
    _flybirds_set_value(state->best, "最高 ", s_preferences.best_score);
    state->hud = _flybirds_box(scoreboard, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(state->hud, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_flex_flow(state->hud, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(state->hud, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(state->hud, APP_UI_GAP_TIGHT, 0);
    (void)_flybirds_label(state->hud, "得分", APP_THEME_FONT_SMALL, FLYBIRDS_MIST);
    state->score = _flybirds_label(state->hud, "0", APP_THEME_FONT_HEAD, FLYBIRDS_HIGHLIGHT);
    lv_obj_set_hidden(state->hud, true);
}

static void _flybirds_build_result(flybirds_page_state_t *state)
{
    const int32_t width = state->game.field_width - 72;
    lv_obj_t *card = _flybirds_block(state->field, width, LV_SIZE_CONTENT, 0x242E67);
    state->result = card;
    lv_obj_set_style_radius(card, 22, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x7287DB), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_pad_all(card, APP_UI_CARD_PAD, 0);
    lv_obj_set_style_pad_row(card, 4, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(card, LV_ALIGN_BOTTOM_MID, 0, -FLYBIRDS_GROUND_HEIGHT - state->ridge_height);
    state->outcome = _flybirds_label(card, "", APP_THEME_FONT_HEAD, FLYBIRDS_MIST);
    (void)_flybirds_label(card, "本局得分", APP_THEME_FONT_SMALL, FLYBIRDS_MIST);
    state->over_score = _flybirds_label(card, "0", APP_THEME_FONT_HUGE, FLYBIRDS_HIGHLIGHT);
    state->over_best = _flybirds_label(card, "", APP_THEME_FONT_SMALL, FLYBIRDS_MIST);
    lv_obj_t *row = app_ui_button_row_create(card, APP_UI_BUTTON_HEIGHT);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, APP_UI_BUTTON_HEIGHT, 0);
    (void)_flybirds_button(row, APP_IMAGE_UI_HOME, LV_SYMBOL_HOME, APP_UI_BUTTON_HEIGHT,
                           false, _flybirds_home_clicked, state);
    (void)_flybirds_button(row, APP_IMAGE_UI_REFRESH, LV_SYMBOL_REFRESH, APP_UI_BUTTON_HEIGHT,
                           true, _flybirds_launch_clicked, state);
    lv_obj_set_hidden(card, true);
}

static void _flybirds_start(const app_manager_page_context_t *context)
{
    (void)context;
    if (s_preferences_loaded)
    {
        return;
    }
    const esp_err_t result = flybirds_app_persistence_load(&s_preferences);
    if (result != ESP_OK)
    {
        LOG_W("preference load failed: %s", esp_err_to_name(result));
        flybirds_app_persistence_defaults(&s_preferences);
    }
    s_preferences_loaded = true;
}

static void _flybirds_mount(const app_manager_page_context_t *context)
{
    flybirds_page_state_t *state = context->state;
    state->root = app_ui_root_create(context->screen, FLYBIRDS_SKY);
    if (state->root == NULL)
    {
        return;
    }
    app_ui_palette_bind(state->root, &s_flybirds_palette);
    _flybirds_build_header(state);
    lv_obj_update_layout(state->root);
    const int32_t hud_height = FLYBIRDS_HUD_HEIGHT + app_ui_safe_edge(APP_UI_SAFE_TOP, 0);
    const int32_t height = lv_obj_get_height(state->root) - hud_height;
    state->field = _flybirds_box(state->root, LV_PCT(100), height);
    lv_obj_set_y(state->field, hud_height);
    lv_obj_set_clickable(state->field, true);
    lv_obj_add_event_cb(state->field, _flybirds_field_pressed, LV_EVENT_PRESSED, state);
    flybirds_game_init(&state->game, (uint16_t)lv_obj_get_width(state->root), (uint16_t)height);
    _flybirds_landscape(state);
    for (size_t index = 0U; index < FLYBIRDS_PIPE_COUNT; ++index)
    {
        state->pipes[index][0] = _flybirds_gate(state->field, true);
        state->pipes[index][1] = _flybirds_gate(state->field, false);
    }
    _flybirds_build_bird(state);
    _flybirds_build_ready(state);
    _flybirds_build_result(state);
    _flybirds_render_field(state);
    state->timer = app_ui_timer_create_passive(_flybirds_tick, FLYBIRDS_TICK_IDLE_MS, state);
}

static void _flybirds_resume(const app_manager_page_context_t *context)
{
    flybirds_page_state_t *state = context->state;
    _flybirds_audio_open(state);
    state->last_step = lv_tick_get();
    if (state->timer != NULL)
    {
        lv_timer_resume(state->timer);
    }
}

static esp_err_t _flybirds_pause(const app_manager_page_context_t *context)
{
    flybirds_page_state_t *state = context->state;
    const esp_err_t result = flybirds_audio_close();
    if (result != ESP_OK)
    {
        return result;
    }
    if (state->timer != NULL)
    {
        lv_timer_pause(state->timer);
    }
    return ESP_OK;
}

static void _flybirds_unmount(const app_manager_page_context_t *context)
{
    flybirds_page_state_t *state = context->state;
    if (state->timer != NULL)
    {
        lv_timer_delete(state->timer);
    }
    if (state->root != NULL)
    {
        lv_obj_delete(state->root);
    }
    memset(state, 0, sizeof(*state));
}

static const app_manager_page_ops_t s_flybirds_ops =
{
    .start = _flybirds_start,
    .mount = _flybirds_mount,
    .resume = _flybirds_resume,
    .pause = _flybirds_pause,
    .unmount = _flybirds_unmount,
};

static const app_manager_page_definition_t s_flybirds_definition =
{
    .ops = &s_flybirds_ops,
    .memory_size = sizeof(flybirds_page_state_t),
};

static const app_manager_page_route_t s_flybirds_routes[] =
{
    {.page_id = "root", .definition = &s_flybirds_definition, .user_data = NULL},
};

APP_MANAGER_APP_EXPORT_META(flybirds, APP_IMAGE_FLYBIRDS_ICON, "飞鸟",
                            APP_MANAGER_ID_FLYBIRDS, "root",
                            APP_MANAGER_APP_FLAG_NONE, s_flybirds_routes, 25U,
                            "点击飞行");
