#include "settings.h"

#include "assets.h"

// The defaults of the other versions are for 1024 x 768. The Wio Terminal has
// the same aspect ratio, so lengths and speeds are scaled by 320 / 1024. Turn
// rate, growth in elements and timings stay, so the game plays the same.
GameSettings settings_default(void)
{
    return (GameSettings){
        .screen_width = 320,
        .screen_height = 240,
        .length_inc_per_beer = 80,
        .side_margin = 16,   // 50
        .top_margin = 31,    // 100
        .bottom_margin = 16, // 50
        .beer_width = ITEM_WIDTH, // 60
        .worm_speed_centi = 58,   // 1.85
        .worm_turn_decimilli = 400,
        .worm_width = 5,          // 17
        .drunk_factor_centi = 600,
        .medkit_visible_ms = 8000,
        .medkit_percent = 30,
    };
}
