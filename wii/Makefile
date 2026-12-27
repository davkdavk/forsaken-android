# Forsaken for the Wii. Needs devkitPPC, libogc and libfat:  make -C wii
ifeq ($(strip $(DEVKITPPC)),)
$(error "Please set DEVKITPPC in your environment. export DEVKITPPC=/opt/devkitpro/devkitPPC")
endif
include $(DEVKITPPC)/wii_rules
.DEFAULT_GOAL := all

ROOT    := ..
OUT     := wii_build$(if $(LEAKS),_leaks)$(if $(PICTURE),_picture)
# Parts for other systems, or replaced by the files here.
SKIP    := android_input.c breakpad.cpp input_dinput.c input_sdl.c main_sdl.c net_enet.c net_enet_2.c net_tracker.c \
           render_disabled.c render_gl1.c render_gl2.c render_gl3.c render_gl_shared.c sound_dsound.c sound_openal.c \
           texture_devil.c texture_png.c texture_sdl.c lua_miniupnp.c private_address.c
GAME    := $(filter-out $(SKIP),$(notdir $(wildcard $(ROOT)/*.c)))
WIISRC  := $(filter-out $(if $(LEAKS),,leak.c),$(wildcard *.c))
LUASRC  := $(wildcard lua/*.c)

OPT     := -O2 -g
CFLAGS  := $(OPT) $(MACHDEP) -std=gnu99 -fcommon -fno-strict-aliasing -include wii_compat.h -Iinclude -Ilua -I. -I$(ROOT) -I$(LIBOGC_INC) \
           -DWII -DBSP -DTEXTURE_PNG -DSOUND_SUPPORT -DDEBUG_ON_WII $(EXTRA)
WARN    := -Wall -Wno-unused -Wno-parentheses -Wno-misleading-indentation -Wno-unused-but-set-variable -Wno-pointer-sign -Wno-missing-braces -Wno-comment -Wno-incompatible-pointer-types
LDFLAGS := -L$(LIBOGC_LIB) -L$(DEVKITPPC)/powerpc-eabi/lib -g $(MACHDEP) -T $(DEVKITPPC)/powerpc-eabi/lib/rvl.ld -Wl,-Map,$(OUT)/forsaken.map
ifdef LEAKS
CFLAGS  += -DLEAKS
LDFLAGS += -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=memalign,--wrap=free
endif
ifdef PICTURE
CFLAGS  += -DCONTROLS_PICTURE
endif
LIBS    := -lwiiuse -lbte -lasnd -lfat -logc -lm

OBJ     := $(addprefix $(OUT)/game/,$(GAME:.c=.o)) $(addprefix $(OUT)/wii/,$(WIISRC:.c=.o)) $(addprefix $(OUT)/,$(LUASRC:.c=.o))

all: $(OUT)/forsaken.dol

$(OUT)/forsaken.dol: $(OUT)/forsaken.elf
	elf2dol $< $@

$(OUT)/forsaken.elf: $(OBJ)
	$(CC) $(LDFLAGS) $^ -L$(LIBOGC_LIB) $(LIBS) -o $@

$(OUT)/game/%.o: $(ROOT)/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DWII_GAME $(WARN) -MMD -c $< -o $@
$(OUT)/wii/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(WARN) -MMD -c $< -o $@
$(OUT)/lua/%.o: lua/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -w -MMD -c $< -o $@

-include $(OBJ:.o=.d)

clean:
	rm -rf $(OUT)
.PHONY: all clean
