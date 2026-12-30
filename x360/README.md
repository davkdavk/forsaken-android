# Forsaken on the Xbox 360

A port of ProjectX to the Xbox 360, for consoles that run unsigned programs (RGH or JTAG). 1280x720 or 1920x1080, single player only.

It is made with [xsdk](https://github.com/xenosworks/xsdk), a free toolkit. Nothing of Microsoft's own kit is used.

## Build
Build xsdk and its compiler as its docs/GETTING_STARTED.md says, then:

    make -C x360 XSDK=~/xsdk XSDK_TOOLCHAIN=~/xsdk-gcc

This makes `x360/x360_build/default.xex`.

## Game files
None are in this repository. Convert the folder that holds your own copy's `data`, `scripts` and `configs` (Python 3, Pillow and numpy):

    python3 x360/tools/x360_data.py IN_FOLDER OUT_FOLDER

Put `controls/controls.png` in `data/textures` of the first folder before you do. Then put the thousands of files into one, and `default.xex` beside it:

    python3 x360/tools/x360_pack.py OUT_FOLDER FINAL_FOLDER

The game also runs from the loose files, if `forsaken.pak` is not there.

## Run
Copy the folder to the hard disk or a USB drive and start `default.xex`.

In Xenia, set `allow_game_relative_writes = true` in its config file, or the game cannot save its settings and stops.

## Controls
The picture is in the game under Controls. It is drawn by `controls/draw_pad.py`; `play()` in `input_x360.c` does what it says, so change both.

## Tests
- `input_test.txt` beside `default.xex` plays button presses by itself; the letters are explained in `input_x360.c`. `@` visits every level in turn.
- The log is `default.log` beside `default.xex`. `[TIME]` lines say how long frames took.

## How it fits together
The files in `wii` that say nothing about the Wii (`shared.c`, `lua`, some headers) are used here too, and so is `lendian.h`: both consoles are big endian and the game's files are not.

## 1920x1080

The same program, copied to a name with `1080` in it (`forsaken-1080.xex`), draws 1920x1080 if the console is set to that. The picture and its depth do not fit in the GPU's own memory at that size, so the frame is recorded and drawn in two halves. xsdk needs `patches/xsdk-display.patch` applied; it also lets the game start in Xenia.

## 3D walls

Pipes, holes and rock painted on the walls can have real depth (parallax mapping), where a picture has a height
map, so far those of Volcano, some of which other levels share. Start, Options, Visuals, 3D WALLS turns it on and off.
It is on at 720p and off at 1080p until changed, and each remembers its own. Only near walls have it, and each pixel
takes 7 reads of a picture. The first version did all walls with 15, which was too slow on a real console.

    python3 relief/relief.py <Forsaken's data folder> <the 360's data folder>

writes the maps (`.rlf`) beside the pictures; they are traced by hand in `relief/relief.py`. `relief/make_shaders.py`
writes the two pixel shaders.
