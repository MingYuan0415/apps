#include "flybirds_game.h"

#include <stddef.h>

#define FLYBIRDS_STEP_LIMIT_MS   100U
#define FLYBIRDS_SUBSTEP_MS      16U
#define FLYBIRDS_GAP_MARGIN      24
#define FLYBIRDS_FIRST_INSET     24
#define FLYBIRDS_SPEED_PER_POINT 2.0F
#define FLYBIRDS_RANDOM_SEED     0x1F3D5B79U

static uint32_t _game_next_random(flybirds_game_t *game)
{
    game->random = game->random * 1664525U + 1013904223U;
    return game->random >> 16;
}

static void _game_place_pipe(flybirds_game_t *game, size_t index, float left)
{
    const size_t previous = (index + FLYBIRDS_PIPE_COUNT - 1U) % FLYBIRDS_PIPE_COUNT;
    const int32_t center = (int32_t)game->pipes[previous].gap_center;
    const int32_t margin = FLYBIRDS_PIPE_GAP / 2 + FLYBIRDS_GAP_MARGIN;
    const int32_t bottom = flybirds_game_play_height(game) - margin;
    const int32_t low = center - FLYBIRDS_MAX_GAP_SHIFT;
    const int32_t high = center + FLYBIRDS_MAX_GAP_SHIFT;
    const int32_t from = low < margin ? margin : low;
    const int32_t to = high > bottom ? bottom : high;
    game->pipes[index] = (flybirds_pipe_t)
    {
        .x = left,
        .gap_center = (float)from + (float)(_game_next_random(game) % (uint32_t)(to - from + 1)),
    };
}

static void _game_enter_over(flybirds_game_t *game)
{
    if (game->phase == FLYBIRDS_PHASE_PLAYING)
    {
        game->phase = FLYBIRDS_PHASE_OVER;
        game->died_event = true;
    }
}

static void _game_advance(flybirds_game_t *game, float dt)
{
    game->bird_velocity += FLYBIRDS_GRAVITY * dt;
    if (game->bird_velocity > FLYBIRDS_MAX_FALL_SPEED)
    {
        game->bird_velocity = FLYBIRDS_MAX_FALL_SPEED;
    }
    game->bird_y += game->bird_velocity * dt;
    if (game->bird_y < 0.0F)
    {
        game->bird_y = 0.0F;
        if (game->bird_velocity < 0.0F)
        {
            game->bird_velocity = 0.0F;
        }
    }

    /* Pipe contacts use a box inset on all four sides: brushing the visual
     * edge is forgiven, while the ground and the score line keep the full
     * visual box. */
    const float hit_left = (float)FLYBIRDS_BIRD_X +
                           (float)FLYBIRDS_BIRD_HITBOX_INSET;
    const float hit_right = (float)FLYBIRDS_BIRD_X +
                            (float)FLYBIRDS_BIRD_WIDTH -
                            (float)FLYBIRDS_BIRD_HITBOX_INSET;
    const float hit_top = game->bird_y +
                          (float)FLYBIRDS_BIRD_HITBOX_INSET;
    const float hit_bottom = game->bird_y +
                             (float)FLYBIRDS_BIRD_HEIGHT -
                             (float)FLYBIRDS_BIRD_HITBOX_INSET;
    const float speed = FLYBIRDS_PIPE_SPEED + (float)game->score * FLYBIRDS_SPEED_PER_POINT;
    const float travel = (speed < FLYBIRDS_MAX_PIPE_SPEED ? speed : FLYBIRDS_MAX_PIPE_SPEED) * dt;
    for (size_t index = 0U; index < FLYBIRDS_PIPE_COUNT; ++index)
    {
        flybirds_pipe_t *pipe = &game->pipes[index];
        pipe->x -= travel;
        if (pipe->x + (float)FLYBIRDS_PIPE_WIDTH < 0.0F)
        {
            _game_place_pipe(game, index,
                             pipe->x + (float)(FLYBIRDS_PIPE_SPACING *
                                               FLYBIRDS_PIPE_COUNT));
            continue;
        }
        if (!pipe->scored && pipe->x + (float)FLYBIRDS_PIPE_WIDTH <
                (float)FLYBIRDS_BIRD_X)
        {
            pipe->scored = true;
            ++game->score;
            game->scored_event = true;
        }
        const bool horizontal_overlap = pipe->x < hit_right &&
                                        pipe->x + (float)FLYBIRDS_PIPE_WIDTH >
                                        hit_left;
        if (horizontal_overlap &&
                (hit_top < flybirds_pipe_gap_top(pipe) ||
                 hit_bottom > flybirds_pipe_gap_bottom(pipe)))
        {
            _game_enter_over(game);
            return;
        }
    }

    if (game->bird_y + (float)FLYBIRDS_BIRD_HEIGHT >
            (float)flybirds_game_play_height(game))
    {
        game->bird_y = (float)flybirds_game_play_height(game) -
                       (float)FLYBIRDS_BIRD_HEIGHT;
        game->bird_velocity = 0.0F;
        _game_enter_over(game);
    }
}

void flybirds_game_init(flybirds_game_t *game, uint16_t width, uint16_t height)
{
    if (game == NULL)
    {
        return;
    }
    if (width >= FLYBIRDS_MIN_FIELD_WIDTH && height >= FLYBIRDS_MIN_FIELD_HEIGHT)
    {
        game->field_width = width;
        game->field_height = height;
    }
    else if (game->field_width < FLYBIRDS_MIN_FIELD_WIDTH ||
             game->field_height < FLYBIRDS_MIN_FIELD_HEIGHT)
    {
        game->field_width = FLYBIRDS_DEFAULT_FIELD_WIDTH;
        game->field_height = FLYBIRDS_DEFAULT_FIELD_HEIGHT;
    }
    game->random = FLYBIRDS_RANDOM_SEED;
    flybirds_game_reset(game);
}

void flybirds_game_reset(flybirds_game_t *game)
{
    if (game == NULL)
    {
        return;
    }
    game->phase = FLYBIRDS_PHASE_READY;
    game->bird_y = ((float)flybirds_game_play_height(game) -
                    (float)FLYBIRDS_BIRD_HEIGHT) * 0.5F;
    game->bird_velocity = 0.0F;
    game->elapsed_ms = 0U;
    game->score = 0U;
    game->scored_event = false;
    game->died_event = false;
    game->pipes[0] = (flybirds_pipe_t)
    {
        .x = (float)game->field_width - FLYBIRDS_PIPE_WIDTH - FLYBIRDS_FIRST_INSET,
        .gap_center = (float)flybirds_game_play_height(game) * 0.5F,
    };
    for (size_t index = 1U; index < FLYBIRDS_PIPE_COUNT; ++index)
    {
        _game_place_pipe(game, index, game->pipes[index - 1U].x + FLYBIRDS_PIPE_SPACING);
    }
}

void flybirds_game_start(flybirds_game_t *game)
{
    if (game == NULL)
    {
        return;
    }
    if (game->phase != FLYBIRDS_PHASE_READY)
    {
        flybirds_game_reset(game);
    }
    game->phase = FLYBIRDS_PHASE_PLAYING;
}

void flybirds_game_flap(flybirds_game_t *game)
{
    if (game == NULL || game->phase == FLYBIRDS_PHASE_OVER)
    {
        return;
    }
    if (game->phase == FLYBIRDS_PHASE_READY)
    {
        flybirds_game_start(game);
    }
    game->bird_velocity = FLYBIRDS_FLAP_VELOCITY;
}

void flybirds_game_step(flybirds_game_t *game, uint32_t dt_ms)
{
    if (game == NULL || game->phase != FLYBIRDS_PHASE_PLAYING)
    {
        return;
    }
    uint32_t remaining = dt_ms > FLYBIRDS_STEP_LIMIT_MS ?
                         FLYBIRDS_STEP_LIMIT_MS : dt_ms;
    game->elapsed_ms += remaining;
    while (remaining > 0U && game->phase == FLYBIRDS_PHASE_PLAYING)
    {
        const uint32_t chunk = remaining > FLYBIRDS_SUBSTEP_MS ?
                               FLYBIRDS_SUBSTEP_MS : remaining;
        _game_advance(game, (float)chunk / 1000.0F);
        remaining -= chunk;
    }
}

bool flybirds_game_take_scored(flybirds_game_t *game)
{
    if (game == NULL || !game->scored_event)
    {
        return false;
    }
    game->scored_event = false;
    return true;
}

bool flybirds_game_take_died(flybirds_game_t *game)
{
    if (game == NULL || !game->died_event)
    {
        return false;
    }
    game->died_event = false;
    return true;
}

float flybirds_pipe_gap_top(const flybirds_pipe_t *pipe)
{
    if (pipe == NULL)
    {
        return 0.0F;
    }
    return pipe->gap_center - (float)FLYBIRDS_PIPE_GAP * 0.5F;
}

float flybirds_pipe_gap_bottom(const flybirds_pipe_t *pipe)
{
    if (pipe == NULL)
    {
        return 0.0F;
    }
    return pipe->gap_center + (float)FLYBIRDS_PIPE_GAP * 0.5F;
}
