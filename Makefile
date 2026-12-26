# Builds Vertigo on Linux with OpenGL and SDL 2. See BUILD.TXT.
#
#   make            build/linux/vertigo
#   make run        build and start it
#   make debug      build/linux-debug/vertigo, stops at memory errors
#   make clean
#
# VERTIGO/makefile is the original one, for DOS and Allegro 4.

CC     ?= gcc
CFLAGS ?= -O2

SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null || sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell pkg-config --libs sdl2 2>/dev/null || sdl2-config --libs 2>/dev/null)

ifeq ($(SDL_LIBS),)
  ifneq ($(MAKECMDGOALS),clean)
    $(error SDL 2 not found. On Debian and Ubuntu: sudo apt install gcc make pkgconf libsdl2-dev)
  endif
endif

# vertigo.c, accel.c and mtable.c include some of the other .c files
GAME = accel aoa360 astro blast blt_inst carrier cgui/cgmenus config effects gen_wing \
       keyinp map message mtable mymath polygrap sound terrain vertigo wreck
PLATFORM = plat_gfx plat_gl plat_gui plat_joystick plat_main plat_sdl plat_sound

BUILD = build/linux
FLAGS = $(CFLAGS)

ifeq ($(DEBUG),1)
  BUILD = build/linux-debug
  FLAGS = -g -Og -fsanitize=address,undefined -fno-omit-frame-pointer
endif

# The game defines its own bool, which newer versions of C do not allow
FLAGS += -std=gnu17 -Wall -Werror=implicit-function-declaration \
         -Wno-unused-result -Wno-unused-but-set-variable

OBJECTS = $(GAME:%=$(BUILD)/%.o) $(PLATFORM:%=$(BUILD)/platform/%.o)

all: $(BUILD)/vertigo

$(BUILD)/vertigo: $(OBJECTS)
	$(CC) $(FLAGS) $(LDFLAGS) -o $@ $(OBJECTS) $(SDL_LIBS) -lm

$(BUILD)/%.o: VERTIGO/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(FLAGS) $(CPPFLAGS) -DCGUI -IVERTIGO/platform -include VERTIGO/platform/djgpp_compat.h \
	  $(SDL_CFLAGS) -MMD -MP -c -o $@ $<

run: all
	$(BUILD)/vertigo

debug:
	$(MAKE) DEBUG=1

clean:
	rm -rf build/linux build/linux-debug

-include $(OBJECTS:.o=.d)

.PHONY: all run debug clean
