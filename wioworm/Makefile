FQBN := Seeeduino:samd:seeed_wio_terminal
BUILD := ./build
PORT ?= /dev/ttyACM0

SKETCH := wioworm.ino $(wildcard *.c *.cpp *.h)
LOGIC := game.c imath.c settings.c

all: $(BUILD)/wioworm.ino.bin

# The generated files are committed, so building needs no ffmpeg
assets:
	python3 tools/gen_assets.py ../cbeerworm/gfx ../cbeerworm/snd .

$(BUILD)/wioworm.ino.bin: $(SKETCH)
	arduino-cli compile -b $(FQBN) --warnings all --build-path $(BUILD) .

# build.sh checks the port first and explains what to do when upload is not possible
upload:
	./build.sh -p $(PORT)

upload-uf2:
	./build.sh -u -p $(PORT)

$(BUILD)/test_game: tests/test_game.c $(LOGIC) $(wildcard *.h)
	mkdir -p $(BUILD)
	$(CC) -std=gnu11 -O2 -Wall -Wextra -Wconversion -Wsign-conversion tests/test_game.c $(LOGIC) -o $@

test: $(BUILD)/test_game
	$(BUILD)/test_game

clean:
	rm -rf $(BUILD)

.PHONY: all assets upload upload-uf2 test clean
