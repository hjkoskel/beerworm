// Kaljamato for the Seeed Studio Wio Terminal.
//
// The game logic is the integer-only C port from ../cbeerworm. The screen is
// never redrawn as a whole while playing: each frame draws the new head, and
// any area that something leaves (the tail, an eaten beer, a medkit) is
// repaired by clearing it and redrawing what overlaps it, clipped to it.
#include <TFT_eSPI.h>

#include "assets.h"
#include "game.h"
#include "sound.h"

static_assert(BEER_PICTURE_COUNT == BEER_COUNT, "one picture per beer");

#define FRAME_US (1000000UL / GAME_FPS)
// Colors of the raylib version
#define COLOR_BLUE_TITLE 0, 121, 241
#define COLOR_BEIGE 211, 176, 131

// Static color bands: an element gets its shade from its position in the ring
// buffer. 32 divides 65536, so the bands carry on when the index wraps.
#define BAND_LENGTH 32
#define BAND_SHADE_STEP 8

typedef enum {
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_GAME_OVER,
} State;

// Half-open rectangle in screen pixels
typedef struct {
    int16_t x0;
    int16_t y0;
    int16_t x1;
    int16_t y1;
} Box;

typedef struct {
    bool left;
    bool right;
    bool up;
    bool down;
    bool press;
    bool any_key; // the three buttons on top
} Buttons;

static TFT_eSPI tft;
static Game game; // static because of the 32 KiB ring buffer
static GameSettings settings;
static Box play_box;
static State state;
static Buttons held;
static uint32_t next_frame_us;
static bool waiting_for_release;

// Disc rows like the raylib version's worm stamp: row y covers x in
// [disc_start[y], disc_start[y] + disc_length[y]) from the top left corner.
static uint8_t disc_start[SETTINGS_MAX_WORM_WIDTH];
static uint8_t disc_length[SETTINGS_MAX_WORM_WIDTH];

// ---- Boxes -----------------------------------------------------------------

static int16_t min16(int16_t a, int16_t b)
{
    return a < b ? a : b;
}

static int16_t max16(int16_t a, int16_t b)
{
    return a > b ? a : b;
}

static Box box_intersect(Box a, Box b)
{
    return (Box){max16(a.x0, b.x0), max16(a.y0, b.y0), min16(a.x1, b.x1), min16(a.y1, b.y1)};
}

static bool box_empty(Box b)
{
    return b.x0 >= b.x1 || b.y0 >= b.y1;
}

static bool box_overlaps(Box a, Box b)
{
    return !box_empty(box_intersect(a, b));
}

static Box disc_box(Point16 p)
{
    int16_t left = (int16_t)(p.x - settings.worm_width / 2);
    int16_t top = (int16_t)(p.y - settings.worm_width / 2);
    return (Box){left, top, (int16_t)(left + settings.worm_width), (int16_t)(top + settings.worm_width)};
}

static Box picture_box(const Picture *picture, Point16 p)
{
    return (Box){p.x, p.y, (int16_t)(p.x + picture->width), (int16_t)(p.y + picture->height)};
}

// ---- Drawing ---------------------------------------------------------------

static void make_disc(uint8_t diameter)
{
    uint16_t limit = (uint16_t)(diameter * diameter);

    // Pixel centers in half pixels from the center of the disc
    for (int16_t y = 0; y < diameter; y++) {
        int16_t dy = (int16_t)(2 * y + 1 - diameter);
        disc_start[y] = 0;
        disc_length[y] = 0;
        for (int16_t x = 0; x < diameter; x++) {
            int16_t dx = (int16_t)(2 * x + 1 - diameter);
            if ((uint16_t)(dx * dx + dy * dy) <= limit) {
                if (disc_length[y] == 0) {
                    disc_start[y] = (uint8_t)x;
                }
                disc_length[y]++;
            }
        }
    }
}

static void draw_disc(Point16 p, uint16_t color, Box clip)
{
    Box box = disc_box(p);

    for (int16_t row = 0; row < settings.worm_width; row++) {
        int16_t y = (int16_t)(box.y0 + row);
        if (y < clip.y0 || y >= clip.y1) {
            continue;
        }
        int16_t x0 = max16((int16_t)(box.x0 + disc_start[row]), clip.x0);
        int16_t x1 = min16((int16_t)(box.x0 + disc_start[row] + disc_length[row]), clip.x1);
        if (x0 < x1) {
            tft.drawFastHLine(x0, y, x1 - x0, color);
        }
    }
}

static uint16_t element_color(uint16_t index)
{
    uint8_t shade = (uint8_t)((index % BAND_LENGTH) * BAND_SHADE_STEP);
    return tft.color565(shade, shade, 255);
}

// pushImage sends pixel data in memory order on the SAMD51, without the byte
// swap that setSwapBytes() promises. The display wants the high byte first, so
// every pixel array is kept byte swapped (fills and text take normal colors).
static void draw_picture(const Picture *picture, Point16 p, Box clip)
{
    Box box = box_intersect(picture_box(picture, p), clip);
    if (box_empty(box)) {
        return;
    }
    for (int16_t y = box.y0; y < box.y1; y++) {
        const uint16_t *row = picture->pixels + (y - p.y) * picture->width + (box.x0 - p.x);
        tft.pushImage(box.x0, y, box.x1 - box.x0, 1, row);
    }
}

// Clears a part of the play area and redraws what is in it: items under the
// worm, the worm from tail to head like when it was drawn.
static void repair(Box area)
{
    area = box_intersect(area, play_box);
    if (box_empty(area)) {
        return;
    }
    tft.fillRect(area.x0, area.y0, area.x1 - area.x0, area.y1 - area.y0, TFT_BLACK);

    draw_picture(&BEER_PICTURES[game.beer_index], game.beer, area);
    if (game.medkit_frames_left != 0) {
        draw_picture(&MEDKIT_PICTURE, game.medkit, area);
    }

    const Worm *worm = &game.worm;
    uint16_t tail_index = (uint16_t)(worm->head_index - worm->count + 1);
    for (uint16_t i = 0; i < worm->count; i++) {
        Point16 p = worm_element(worm, i);
        if (box_overlaps(disc_box(p), area)) {
            draw_disc(p, element_color((uint16_t)(tail_index + i)), area);
        }
    }
}

static uint8_t lerp8(uint8_t a, uint8_t b, int32_t t, int32_t span)
{
    return (uint8_t)(a + ((int32_t)b - a) * t / span);
}

// The raylib version's gradient quad: beige, black, yellow and red corners
static void draw_background(Box area)
{
    static const uint8_t TOP_LEFT[3] = {211, 176, 131};
    static const uint8_t TOP_RIGHT[3] = {230, 41, 55};
    static const uint8_t BOTTOM_LEFT[3] = {0, 0, 0};
    static const uint8_t BOTTOM_RIGHT[3] = {253, 249, 0};
    int32_t width = settings.screen_width - 1;
    int32_t height = settings.screen_height - 1;
    uint16_t line[320];

    for (int16_t y = area.y0; y < area.y1; y++) {
        for (int16_t x = area.x0; x < area.x1; x++) {
            uint8_t rgb[3];
            for (uint8_t c = 0; c < 3; c++) {
                uint8_t top = lerp8(TOP_LEFT[c], TOP_RIGHT[c], x, width);
                uint8_t bottom = lerp8(BOTTOM_LEFT[c], BOTTOM_RIGHT[c], x, width);
                rgb[c] = lerp8(top, bottom, y, height);
            }
            line[x - area.x0] = __builtin_bswap16(tft.color565(rgb[0], rgb[1], rgb[2]));
        }
        tft.pushImage(area.x0, y, area.x1 - area.x0, 1, line);
    }
}

static void draw_status(void)
{
    int16_t top = (int16_t)(settings.screen_height - settings.bottom_margin);
    draw_background((Box){0, top, (int16_t)settings.screen_width, (int16_t)settings.screen_height});

    char text[40];
    uint16_t drunk = game.worm.drunk_centi;
    snprintf(text, sizeof(text), "Alc: %d.%02d Score: %d", drunk / 100, drunk % 100, game.score);
    tft.setTextFont(2); // 16 pixels, the height of the footer
    tft.setTextColor(tft.color565(COLOR_BEIGE));
    tft.drawString(text, settings.screen_width / 3, top);
}

static void draw_screen(void)
{
    draw_background((Box){0, 0, (int16_t)settings.screen_width, (int16_t)settings.screen_height});
    tft.setTextFont(4); // 26 pixels
    tft.setTextColor(tft.color565(COLOR_BLUE_TITLE));
    tft.drawString("Kaljamato", settings.screen_width / 6, (settings.top_margin - 26) / 2);
    draw_status();
    repair(play_box);
}

static void draw_game_over(void)
{
    char text[48];
    uint16_t drunk = game.max_drunk_centi;

    tft.fillScreen(TFT_BLACK);
    tft.setTextFont(2);
    tft.setTextColor(TFT_WHITE);
    snprintf(text, sizeof(text), "GAME OVER, max drunkness %d.%02d", drunk / 100, drunk % 100);
    tft.drawString(text, 10, 10);
    snprintf(text, sizeof(text), "Score: %d", game.score);
    tft.drawString(text, 10, 30);
    tft.drawString("Press anything for a new game", 10, 70);
}

// ---- Game ------------------------------------------------------------------

static void new_game(void)
{
    // The random numbers carry on, so the next game is different
    static bool first = true;
    uint16_t rng = game.rng;

    int16_t beer_heights[BEER_COUNT];
    for (uint8_t i = 0; i < BEER_COUNT; i++) {
        beer_heights[i] = (int16_t)BEER_PICTURES[i].height;
    }
    game_init(&game, &settings, beer_heights, (int16_t)MEDKIT_PICTURE.height);
    if (!first) {
        game.rng = rng;
    }
    first = false;

    state = STATE_PLAYING;
    draw_screen();
}

static void game_over(void)
{
    sound_play(&SOUND_GAME_OVER);
    state = STATE_GAME_OVER;
    waiting_for_release = true; // the turn that ended the game is still held
    draw_game_over();
}

static void play_frame(const Buttons *pressed)
{
    Worm *worm = &game.worm;

    if (held.right) {
        worm_turn(worm, true);
    }
    if (held.left) {
        worm_turn(worm, false);
    }
    if (pressed->press) {
        state = STATE_PAUSED;
        return;
    }
    if (pressed->any_key) {
        game_over(); // like ESC in the other versions
        return;
    }

    uint16_t old_count = worm->count;
    Point16 old_tail = worm_element(worm, 0);
    Point16 old_beer = game.beer;
    const Picture *old_beer_picture = &BEER_PICTURES[game.beer_index];
    bool medkit_was_visible = game.medkit_frames_left != 0;
    Point16 old_medkit = game.medkit;

    uint8_t events = game_step(&game);
    bool medkit_visible = game.medkit_frames_left != 0;
    bool beer = (events & GAME_EVENT_BEER) != 0;

    if (worm->count == old_count) {
        repair(disc_box(old_tail));
    }
    if (beer) {
        repair(picture_box(old_beer_picture, old_beer));
        repair(picture_box(&BEER_PICTURES[game.beer_index], game.beer));
    }
    // A beer can also move a visible medkit
    if (medkit_was_visible && (!medkit_visible || beer)) {
        repair(picture_box(&MEDKIT_PICTURE, old_medkit));
    }
    if (medkit_visible && (!medkit_was_visible || beer)) {
        repair(picture_box(&MEDKIT_PICTURE, game.medkit));
    }
    draw_disc(worm_head(worm), element_color(worm->head_index), play_box);

    if (events & GAME_EVENT_MEDKIT) {
        sound_play(&SOUND_WOHOO);
    }
    if (beer) {
        sound_play(&SOUND_DRINK);
    }
    if (events & (GAME_EVENT_MEDKIT | GAME_EVENT_BEER)) {
        draw_status();
    }
    if (events & GAME_EVENT_DEAD) {
        game_over();
    }
}

static Buttons read_buttons(void)
{
    // All buttons pull the pin low when pressed
    return (Buttons){
        .left = digitalRead(WIO_5S_LEFT) == LOW,
        .right = digitalRead(WIO_5S_RIGHT) == LOW,
        .up = digitalRead(WIO_5S_UP) == LOW,
        .down = digitalRead(WIO_5S_DOWN) == LOW,
        .press = digitalRead(WIO_5S_PRESS) == LOW,
        .any_key = digitalRead(WIO_KEY_A) == LOW || digitalRead(WIO_KEY_B) == LOW
                   || digitalRead(WIO_KEY_C) == LOW,
    };
}

static bool any_button(const Buttons *b)
{
    return b->left || b->right || b->up || b->down || b->press || b->any_key;
}

void setup(void)
{
    static const uint8_t PINS[] = {WIO_5S_UP, WIO_5S_DOWN, WIO_5S_LEFT, WIO_5S_RIGHT,
                                   WIO_5S_PRESS, WIO_KEY_A, WIO_KEY_B, WIO_KEY_C};
    for (uint8_t pin : PINS) {
        pinMode(pin, INPUT_PULLUP);
    }

    tft.begin();
    tft.setRotation(3); // landscape, buttons on top
    sound_init();

    settings = settings_default();
    make_disc((uint8_t)settings.worm_width);
    play_box = (Box){
        (int16_t)settings.side_margin,
        (int16_t)settings.top_margin,
        (int16_t)(settings.screen_width - settings.side_margin),
        (int16_t)(settings.screen_height - settings.bottom_margin),
    };

    new_game();
    next_frame_us = micros();
}

void loop(void)
{
    uint32_t now = micros();
    if ((int32_t)(now - next_frame_us) < 0) {
        return;
    }
    // Slows down instead of catching up when a frame takes too long
    next_frame_us = ((now - next_frame_us) > FRAME_US) ? now + FRAME_US : next_frame_us + FRAME_US;

    Buttons now_held = read_buttons();
    Buttons pressed = {
        .left = now_held.left && !held.left,
        .right = now_held.right && !held.right,
        .up = now_held.up && !held.up,
        .down = now_held.down && !held.down,
        .press = now_held.press && !held.press,
        .any_key = now_held.any_key && !held.any_key,
    };
    held = now_held;

    switch (state) {
    case STATE_PLAYING:
        play_frame(&pressed);
        break;
    case STATE_PAUSED:
        if (pressed.press) {
            state = STATE_PLAYING;
        } else if (pressed.any_key) {
            game_over();
        }
        break;
    case STATE_GAME_OVER:
        if (waiting_for_release) {
            waiting_for_release = any_button(&held);
        } else if (any_button(&pressed)) {
            new_game();
        }
        break;
    }
}
