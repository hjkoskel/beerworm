// Tests for the game logic on the build machine: make test
#include <stdio.h>

#include "../game.h"
#include "../imath.h"

static int failures = 0;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("%s:%d: FAILED %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                              \
        }                                                            \
    } while (0)

#define CHECK_NEAR(a, b, tolerance) CHECK((a) >= (b) - (tolerance) && (a) <= (b) + (tolerance))

static Game game;

static void start_game(void)
{
    GameSettings s = settings_default();
    const int16_t heights[BEER_COUNT] = {35, 34, 35, 35, 35};
    game_init(&game, &s, heights, 17);
}

static void test_conversions(void)
{
    start_game();
    CHECK(game.worm.turn_step == 417); // 0.04 rad, as in the other versions
    CHECK(game.worm.speed_q8 == 148);  // 0.58 pixels
    CHECK(game.worm.width == 5);
    CHECK(game.medkit_visible_frames == 480);
    CHECK(game.play_area.x == 16 && game.play_area.y == 31);
    CHECK(game.play_area.width == 288 && game.play_area.height == 193);
    CHECK(game.beer.x == 160 && game.beer.y == 120);
}

static void test_full_circle(void)
{
    start_game();
    Worm *w = &game.worm;
    Point16 start = worm_head(w);

    // 65536 / 417 frames makes one round, the radius is 0.58 / 0.04 pixels
    int16_t max_y = start.y;
    for (uint16_t i = 0; i < 157; i++) {
        worm_turn(w, true);
        worm_move(w, &game.rng);
        if (worm_head(w).y > max_y) {
            max_y = worm_head(w).y;
        }
    }
    Point16 end = worm_head(w);
    CHECK_NEAR(end.x, start.x, 2);
    CHECK_NEAR(end.y, start.y, 2);
    CHECK_NEAR(max_y - start.y, 14, 1);
}

static void test_self_collision(void)
{
    start_game();
    Worm *w = &game.worm;

    w->length = 400;
    bool hit = false;
    for (uint16_t i = 0; i < 200 && !hit; i++) {
        worm_turn(w, true);
        worm_move(w, &game.rng);
        hit = worm_hit_self(w);
    }
    CHECK(hit);

    start_game();
    w->length = 400;
    for (uint16_t i = 0; i < 300; i++) {
        worm_move(w, &game.rng);
        CHECK(!worm_hit_self(w));
    }
}

static void test_ring_buffer_wraps(void)
{
    start_game();
    Worm *w = &game.worm;
    w->length = WORM_CAPACITY;

    // Circles long enough to fill the buffer and wrap the uint16_t index too
    for (uint32_t i = 0; i < 70000; i++) {
        worm_turn(w, true);
        worm_move(w, &game.rng);
    }
    CHECK(w->count == WORM_CAPACITY);
    Point16 head = worm_element(w, (uint16_t)(w->count - 1));
    CHECK(head.x == worm_head(w).x && head.y == worm_head(w).y);
    for (uint16_t i = 1; i < w->count; i++) {
        Point16 a = worm_element(w, (uint16_t)(i - 1));
        Point16 b = worm_element(w, i);
        CHECK_NEAR(a.x, b.x, 1);
        CHECK_NEAR(a.y, b.y, 1);
    }
}

static void test_length_stops_at_capacity(void)
{
    start_game();
    Worm *w = &game.worm;
    w->length = WORM_CAPACITY - 10;
    Point16 head = worm_head(w);
    game.beer = (Point16){(int16_t)(head.x - 5), (int16_t)(head.y - 5)};
    CHECK(game_step(&game) & GAME_EVENT_BEER);
    CHECK(w->length == WORM_CAPACITY);
}

static void test_beer(void)
{
    start_game();
    Worm *w = &game.worm;
    Point16 head = worm_head(w);

    game.beer = (Point16){(int16_t)(head.x - 10), (int16_t)(head.y - 5)};
    uint8_t events = game_step(&game);
    CHECK(events == GAME_EVENT_BEER);
    CHECK(game.score == 1);
    CHECK(w->length == WORM_START_LENGTH + 80);
    CHECK(w->drunk_centi == 1);
}

static void test_items_spawn_inside_play_area(void)
{
    start_game();
    game.medkit_percent = 100;
    for (uint16_t i = 0; i < 5000; i++) {
        Worm *w = &game.worm;
        w->body[WORM_SLOT(w->head_index)] = (Point16){100, 100};
        w->angle = 0;
        game.beer = (Point16){90, 90};
        int16_t max_y = (int16_t)(31 + 193 - game.beer_heights[game.beer_index]);

        CHECK(game_step(&game) & GAME_EVENT_BEER);
        CHECK(game.beer.x >= 16 && game.beer.x < 16 + 288 - 19);
        CHECK(game.beer.y >= 31 && game.beer.y < max_y);
        CHECK(game.medkit.x >= 16 && game.medkit.x < 16 + 288 - 19);
        CHECK(game.medkit.y >= 31 && game.medkit.y < max_y);
    }
}

static void test_leaving_play_area_kills(void)
{
    start_game();
    game.beer = (Point16){280, 40};
    uint16_t frames = 0;
    uint8_t events = GAME_EVENT_NONE;
    while (!(events & GAME_EVENT_DEAD) && frames < 1000) {
        events = game_step(&game);
        frames++;
    }
    CHECK(events & GAME_EVENT_DEAD);
    // From y=62 to the bottom of the play area at y=224, at 0.578 pixels per frame
    CHECK_NEAR(frames, 280, 2);
}

int main(void)
{
    test_conversions();
    test_full_circle();
    test_self_collision();
    test_ring_buffer_wraps();
    test_length_stops_at_capacity();
    test_beer();
    test_items_spawn_inside_play_area();
    test_leaving_play_area_kills();

    if (failures != 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
