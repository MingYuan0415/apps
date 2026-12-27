#include "home_school.h"

#include <math.h>
#include <stddef.h>

#define HOME_WATER_TOP  48
#define HOME_SAND_INSET 16
#define HOME_MOUTH_X    8

/* Different cruising heights keep the silhouettes apart between feeds. */
static const float s_lane[HOME_FISH_COUNT] = {0.46F, 0.79F, 0.58F, 0.68F};

static int _home_bound(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static unsigned _home_random(home_school_t *school, unsigned range)
{
    school->seed = school->seed * 1664525U + 1013904223U;
    return (school->seed >> 16) % range;
}

static void _home_roam(home_school_t *school, int index)
{
    home_fish_t *fish = &school->fish[index];
    const int edge = HOME_FISH_WIDTH / 2 + (int)_home_random(school, school->width / 4);
    /* Turn away after a bite, leaving space for the next fish. */
    const bool right = fish->bubble ? fish->left : fish->x < school->width / 2;
    fish->goal_x = right ? school->width - 1 - edge : edge;
    fish->goal_y = s_lane[index] * school->height + (int)_home_random(school, 5) - 2;
}

void home_school_init(home_school_t *school, int width, int height)
{
    static const float start[HOME_FISH_COUNT] = {0.26F, 0.55F, 0.76F, 0.35F};
    *school = (home_school_t)
    {
        .width = width, .height = height, .seed = 2509U
    };
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        home_fish_t *fish = &school->fish[i];
        fish->x = width * start[i];
        fish->y = height * s_lane[i];
        fish->left = fish->x > width / 2;
        _home_roam(school, i);
    }
}

void home_school_feed(home_school_t *school, int x, int y)
{
    const int center = _home_bound(x, 5, school->width - 6);
    const int top = _home_bound(y, HOME_WATER_TOP, school->height - HOME_SAND_INSET - 10);
    home_pellet_t *drop = school->food + school->next;
    drop[0] = (home_pellet_t)
    {
        .x = center - 3, .y = top, .age = 1
    };
    drop[1] = (home_pellet_t)
    {
        .x = center + 3, .y = top + 2, .age = 1
    };
    drop[2] = (home_pellet_t)
    {
        .x = center, .y = top + 5, .age = 1
    };
    school->next = (school->next + 3U) % HOME_FOOD_COUNT;
}

static home_pellet_t *_home_nearest(home_school_t *school, const home_fish_t *fish)
{
    home_pellet_t *nearest = NULL;
    float best = INFINITY;
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        home_pellet_t *food = &school->food[i];
        if (food->age <= 2)
        {
            continue;
        }
        const float dx = fish->x - food->x;
        const float dy = fish->y - food->y;
        const float distance = dx * dx + dy * dy;
        /* A nearby fish sees a new pellet first. Targets are never reserved. */
        const int radius = (food->age - 2) * 10;
        if (distance < best && distance <= radius * radius)
        {
            best = distance;
            nearest = food;
        }
    }
    return nearest;
}

static void _home_swim(home_school_t *school, int index)
{
    static const float cruise[HOME_FISH_COUNT] = {0.46F, 0.62F, 0.37F, 0.72F};
    home_fish_t *fish = &school->fish[index];
    home_pellet_t *food = fish->bubble ? NULL : _home_nearest(school, fish);
    float x = fish->goal_x, y = fish->goal_y;
    float speed = cruise[index];
    if (food != NULL)
    {
        fish->rest = 0;
        /* Approach with the mouth, including pellets against either wall. */
        const int reach = HOME_FISH_WIDTH / 2 + HOME_MOUTH_X;
        fish->left = food->x < reach || (food->x < school->width - reach && food->x < fish->x);
        x = food->x + (fish->left ? HOME_MOUTH_X : -HOME_MOUTH_X);
        x = _home_bound((int)x, HOME_FISH_WIDTH / 2, school->width - 1 - HOME_FISH_WIDTH / 2);
        y = food->y;
        speed = 1.7F + cruise[index];
    }
    else if (fish->rest > 0)
    {
        --fish->rest;
        return;
    }
    else
    {
        fish->left = x < fish->x;
        /* Fan out after a chase, even if the next turn is across the tank. */
        fish->y += fminf(1.25F, fmaxf(-1.25F, (y - fish->y) * 0.12F));
        if (fish->bubble > 0)
        {
            --fish->bubble;
            speed *= 2;
        }
    }

    const float dx = x - fish->x;
    const float dy = y - fish->y;
    const float distance = sqrtf(dx * dx + dy * dy);
    if (distance > speed)
    {
        fish->x += speed * dx / distance;
        fish->y += speed * dy / distance;
        return;
    }
    if (food != NULL)
    {
        food->age = 0;
        fish->bubble = HOME_BUBBLE_FRAMES;
        fish->bubble_x = food->x;
        fish->bubble_y = food->y;
    }
    else if (fish->bubble == 0)
    {
        fish->rest = _home_random(school, 15);
    }
    _home_roam(school, index);
}

void home_school_step(home_school_t *school)
{
    ++school->frame;
    const int sand = school->height - HOME_SAND_INSET;
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        home_pellet_t *food = &school->food[i];
        if (food->age == 0)
        {
            continue;
        }
        ++food->age;
        if (food->age % 4U == 0U && food->y < sand)
        {
            ++food->y;
        }
        /* A bottom-edge tap still gives a distant fish time to catch up. */
        if (food->y == sand && food->age * HOME_SWIM_MS >= 4000U)
        {
            food->age = 0;
        }
    }
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        _home_swim(school, i);
    }
}
