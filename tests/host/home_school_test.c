#include "home_school.h"

#include <assert.h>
#include <math.h>

static int _home_count_food(const home_school_t *school)
{
    int count = 0;
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        if (school->food[i].age != 0)
        {
            ++count;
        }
    }
    return count;
}

static void _home_check_bounds(const home_school_t *school)
{
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        const home_fish_t *fish = &school->fish[i];
        assert(fish->x >= HOME_FISH_WIDTH / 2 - 1e-3F);
        assert(fish->x <= school->width - 1 - HOME_FISH_WIDTH / 2 + 1e-3F);
        assert(fish->y >= HOME_FISH_HEIGHT / 2 - 1e-3F);
        assert(fish->y <= school->height - 1 - HOME_FISH_HEIGHT / 2 + 1e-3F);
    }
    for (int i = 0; i < HOME_FOOD_COUNT; ++i)
    {
        const home_pellet_t *food = &school->food[i];
        if (food->age != 0)
        {
            assert(food->x >= 0 && food->x < school->width);
            assert(food->y >= 0 && food->y < school->height);
        }
    }
}

static void _home_check_feed(int width, int height, int x, int y)
{
    home_school_t school;
    home_school_init(&school, width, height);
    assert(_home_count_food(&school) == 0);

    home_school_feed(&school, x, y);
    assert(_home_count_food(&school) == 3);

    bool eater[HOME_FISH_COUNT] = {false};
    int eaters = 0;
    int bites = 0;
    for (int frame = 0; frame < 80 && _home_count_food(&school); ++frame)
    {
        home_school_step(&school);
        _home_check_bounds(&school);
        for (int i = 0; i < HOME_FISH_COUNT; ++i)
        {
            if (school.fish[i].bubble != HOME_BUBBLE_FRAMES)
            {
                continue;
            }
            ++bites;
            eaters += !eater[i];
            eater[i] = true;
        }
    }
    assert(_home_count_food(&school) == 0);
    assert(bites == 3);
    assert(eaters >= 2);

    for (int frame = 0; frame < 40; ++frame)
    {
        home_school_step(&school);
    }
    for (int i = 0; i < HOME_FISH_COUNT; ++i)
    {
        const home_fish_t *fish = &school.fish[i];
        assert(fish->bubble == 0);
        assert(fabsf(fish->goal_y - fish->y) < 5.0F);
    }
}

static void _home_check_school(int width, int height)
{
    _home_check_feed(width, height, width / 2, height / 2);
    _home_check_feed(width, height, 0, height - 1);
    _home_check_feed(width, height, width - 1, height - 1);
    _home_check_feed(width, height, width / 2, 0);

    home_school_t school;
    home_school_init(&school, width, height);
    for (int i = 0; i < 12; ++i)
    {
        home_school_feed(&school, i & 1 ? width - 1 : 0, i & 2 ? height - 1 : 0);
    }
    assert(_home_count_food(&school) == HOME_FOOD_COUNT);
    for (int frame = 0; frame < 500; ++frame)
    {
        home_school_step(&school);
        _home_check_bounds(&school);
    }
    assert(_home_count_food(&school) == 0);
    const float start = school.fish[0].x;
    for (int frame = 0; frame < 40; ++frame)
    {
        home_school_step(&school);
    }
    assert(school.fish[0].x != start);
}

int main(void)
{
    _home_check_school(92, 112);
    _home_check_school(80, 120);
    return 0;
}
