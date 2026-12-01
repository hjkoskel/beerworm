// Game settings. The other versions read these from the command line, here
// they are fixed in settings.c and scaled to the 320 x 240 screen.
//
// Every value is an integer, in the unit named by the field:
// worm_speed_centi = 58 means 0.58 pixels per frame.
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_MAX_WORM_WIDTH 180 // 2 * 179^2 still fits in uint16_t

typedef struct {
    uint16_t screen_width;        // pixels
    uint16_t screen_height;       // pixels
    uint16_t length_inc_per_beer; // worm elements

    uint16_t side_margin;      // pixels
    uint16_t top_margin;       // pixels
    uint16_t bottom_margin;    // pixels

    uint16_t beer_width;       // pixels, must match ITEM_WIDTH of the assets

    uint16_t worm_speed_centi;    // 1/100 pixels per frame
    uint16_t worm_turn_decimilli; // 1/10000 radians per frame
    uint16_t worm_width;          // pixels

    uint16_t drunk_factor_centi; // 1/100

    uint16_t medkit_visible_ms; // milliseconds
    uint16_t medkit_percent;    // probability of a medkit per beer
} GameSettings;

GameSettings settings_default(void);

#ifdef __cplusplus
}
#endif

#endif
