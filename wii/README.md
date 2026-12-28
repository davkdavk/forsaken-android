# Forsaken on the Wii

A port of ProjectX to the Wii: GX graphics, ASND sound, Wii Remote with Nunchuk, Classic Controller and GameCube pad. Single player only; there is no network play.

## Build
Needs devkitPPC, libogc and libfat. Apply `wii/patches/libogc-nunchuk.patch` to libogc and rebuild its libwiiuse: without it a
Nunchuk that does not answer the first time stays dead until the Remote connects again. The game also builds without it.

    make -C wii

This makes `wii/wii_build/forsaken.dol`. Copy it to `apps/forsaken/boot.dol` on the SD card with the two files in `wii/hbc`.

## Game files
None are in this repository. Convert the folder that holds your own copy's `data`, `scripts` and `configs` (Python 3, Pillow and numpy):

    python3 wii/tools/wii_data.py IN_FOLDER OUT_FOLDER

and put the result in `forsaken` on the SD card, so that there is a folder `forsaken/data`.

## Tests
- `forsaken/input_test.txt` on the card plays button presses by itself; the letters are explained in `input_wii.c`. `@` visits every level in turn.
- `make -C wii LEAKS=1` makes a build that reports lost memory and writes past the end of a block.
- The game writes `forsaken/debug.log`. `[TIME]` lines say how long frames took.

## Notes
- The level and model files are little endian and often at odd addresses. Read them with the macros in `lendian.h`: a float read straight from an odd address stops a real Wii, but not Dolphin.
- Saved games are in the Wii's own byte order, so they cannot be moved to or from a PC.
