# Forsaken for the Xbox 360. Needs xsdk (github.com/xenosworks/xsdk) and its compiler:
#   make -C x360 XSDK=~/xsdk XSDK_TOOLCHAIN=~/xsdk-gcc
XSDK           ?= $(HOME)/xsdk
XSDK_TOOLCHAIN ?= $(HOME)/xsdk-gcc
PREFIX  := $(XSDK_TOOLCHAIN)/bin/powerpc-xsdk-elf-
CC      := $(PREFIX)gcc
VERSION := 0.1.0.0

ROOT    := ..
OUT     := x360_build
# Parts for other systems, or replaced by the files here.
SKIP    := android_input.c breakpad.cpp input_dinput.c input_sdl.c main_sdl.c net_enet.c net_enet_2.c net_tracker.c \
           render_disabled.c render_gl1.c render_gl2.c render_gl3.c render_gl_shared.c sound_dsound.c sound_openal.c \
           texture_devil.c texture_png.c texture_sdl.c lua_miniupnp.c private_address.c
GAME    := $(filter-out $(SKIP),$(notdir $(wildcard $(ROOT)/*.c)))
OWN     := $(wildcard *.c)
LUASRC  := $(notdir $(wildcard ../wii/lua/*.c))
SHADERS := $(wildcard shaders/*.vert shaders/*.frag)

CFLAGS  := -O2 -g -mcpu=cell -fno-pic -std=gnu17 -fcommon -fno-strict-aliasing -include wii_compat.h -Iinclude -I../wii/include -I../wii/lua -I. -I$(ROOT) -I$(OUT) \
           -I$(XSDK)/include -DX360 -DBSP -DTEXTURE_PNG -DSOUND_SUPPORT -DCONTROLS_PICTURE $(EXTRA)
WARN    := -Wall -Wno-unused -Wno-parentheses -Wno-misleading-indentation -Wno-unused-but-set-variable -Wno-pointer-sign -Wno-missing-braces -Wno-comment -Wno-incompatible-pointer-types
LDFLAGS := -static -nostdlib -T $(XSDK)/src/xsdk.ld -Wl,-Map,$(OUT)/forsaken.map,--wrap=fopen,--wrap=stat,--wrap=access

OBJ     := $(addprefix $(OUT)/game/,$(GAME:.c=.o)) $(addprefix $(OUT)/own/,$(OWN:.c=.o)) $(OUT)/own/shared.o $(addprefix $(OUT)/lua/,$(LUASRC:.c=.o))

all: $(OUT)/default.xex

$(OUT)/default.xex: $(OUT)/forsaken.elf
	$(PREFIX)objdump -d $< | python3 $(XSDK)/tools/xenia_scan.py
	python3 $(XSDK)/tools/elf2xex.py --title-id 0x46534B31 --title-name "Forsaken" --version $(VERSION) $< $@

$(OUT)/forsaken.elf: $(OBJ) $(XSDK)/build/libxsdk.a
	$(CC) $(LDFLAGS) $(OBJ) -Wl,--start-group $(XSDK)/build/libxsdk.a -lc -lm -lgcc -Wl,--end-group -o $@

$(OUT)/forsaken_shaders.h: $(SHADERS)
	@mkdir -p $(@D)
	python3 $(XSDK)/tools/build_shaders.py --output $@ $(SHADERS)

$(OUT)/game/%.o: $(ROOT)/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DWII_GAME $(WARN) -MMD -c $< -o $@
$(OUT)/own/%.o: %.c $(OUT)/forsaken_shaders.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(WARN) -MMD -c $< -o $@
$(OUT)/own/shared.o: ../wii/shared.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(WARN) -MMD -c $< -o $@
$(OUT)/lua/%.o: ../wii/lua/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -w -MMD -c $< -o $@

-include $(OBJ:.o=.d)

clean:
	rm -rf $(OUT)
.PHONY: all clean
