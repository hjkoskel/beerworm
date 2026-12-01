# Kaljamato for the Wio Terminal

Port of the game to the [Seeed Studio Wio Terminal](https://wiki.seeedstudio.com/Wio-Terminal-Getting-Started/), based on the integer-only C port in `../cbeerworm`. The game logic (`game.c`, `imath.c`) is the same code, except that the worm's ring buffer is smaller.

## Building

Needs [arduino-cli](https://arduino.github.io/arduino-cli/) with the Seeed SAMD core, which includes the LCD library:

~~~sh
arduino-cli config add board_manager.additional_urls https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json
arduino-cli core install Seeeduino:samd
~~~

~~~sh
make           # build/wioworm.ino.bin
make upload    # ./build.sh -p /dev/ttyACM0, other port with PORT=...
make upload-uf2  # ./build.sh -u, copies a UF2 file to the bootloader USB drive
make test      # game logic tests on the build machine
make assets    # regenerates assets.c and assets.h, needs ffmpeg
~~~

`build.sh` runs the tests, compiles and uploads. Before uploading it checks that the Wio Terminal is on USB, the port is usable, and that ModemManager or the usb-storage driver do not disturb the bootloader, and offers fixes. If the upload does not find the board, slide the power switch down twice quickly for the bootloader (blue LED pulses).

The generated `assets.c` and `assets.h` are committed, so ffmpeg is only needed if the images or sounds change. The sketch also opens in the Arduino IDE, with the board set to "Seeeduino Wio Terminal".

## Controls

| Input | function |
|-------|----------|
| 5-way switch left  | turn left |
| 5-way switch right | turn right |
| 5-way switch press | pause |
| any button on top  | end the game |
| anything on the game over screen | new game |

## How it works

**Screen.** 320 x 240, the same 4:3 as the other versions' default 1024 x 768, so every length and speed is scaled by 320 / 1024 (see `settings.c`). The turn rate, the growth per beer and the timings are not scaled, so the game plays the same. The worm is 5 pixels wide, beers and the medkit 19.

**Drawing.** The screen is only drawn as a whole when a game starts. After that each frame draws the new head, and every area that something leaves is repaired: the old tail, an eaten beer, a medkit that is picked up, times out or moves. Repairing clears the area to black and redraws the items and worm elements that overlap it, clipped to it. The footer is redrawn when the score or drunkness changes.

**Sound.** The buzzer pin is driven with 187.5 kHz PWM from TCC0, and TC4 changes the duty cycle 8000 times per second from 8-bit samples, so the original sound clips play, though thinly on a buzzer. `tools/gen_assets.py` cuts the bass under 300 Hz, which the buzzer cannot play, and normalizes the volume.

**Memory.** The worm takes 32 KiB of the 192 KiB RAM, for 8192 elements. Images and sounds take 23 KiB of flash.

## Differences from the C version

- Settings are fixed in `settings.c` instead of command line flags.
- The worm's length is capped at 8192 elements, reached after about 100 beers.
- Color bands stay in place on the worm's body, like in the C64 version. The other versions recolor the whole worm every frame. The bands are 32 elements long instead of 26.
- The game over screen starts a new game instead of exiting, and the random numbers carry on, so the next game is different.
- A new sound cuts off the one playing instead of mixing with it.
- The game slows down instead of skipping frames if a frame takes longer than 1/60 s.
