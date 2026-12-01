// Sample playback on the Wio Terminal's buzzer.
#ifndef SOUND_H
#define SOUND_H

#include "assets.h"

void sound_init(void);
// Starts a sound, cutting off the one that is playing. Does not block.
void sound_play(const Sample *sample);

#endif
