# Compiles the game into libvertigo.so. Called by ../build.ps1.

LOCAL_PATH := $(call my-dir)/../../VERTIGO

include $(CLEAR_VARS)

# vertigo.c, accel.c and mtable.c include some of the other .c files
GAME     := accel aoa360 astro blast blt_inst carrier cgui/cgmenus config effects gen_wing \
            keyinp map message mtable mymath polygrap sound terrain vertigo wreck
PLATFORM := plat_android plat_gfx plat_gl plat_gui plat_joystick plat_main \
            plat_sound plat_touch

LOCAL_MODULE     := vertigo
LOCAL_SRC_FILES  := $(GAME:%=%.c) $(PLATFORM:%=platform/%.c)
LOCAL_C_INCLUDES := $(LOCAL_PATH)/platform $(NDK_ROOT)/sources/android/native_app_glue

# The game was written for a "char" with a sign, which ARM does not have otherwise.
# Without -ffp-contract, ARM would round differently from the other systems.
# _GNU_SOURCE is for funopen() in plat_android.c.
LOCAL_CFLAGS     := -std=gnu17 -D_GNU_SOURCE -DCGUI -DTOUCH_CONTROLS -DOPENGL_ES \
                    -include $(LOCAL_PATH)/platform/djgpp_compat.h \
                    -fsigned-char -ffp-contract=off \
                    -Wall -Werror=implicit-function-declaration -Wno-unused-but-set-variable \
                    -Wno-absolute-value -Wno-invalid-source-encoding
LOCAL_LDLIBS     := -landroid -llog -lEGL -laaudio -lm

# The debug version ends with a report in the log when it reads outside of an array
ifeq ($(VERTIGO_CHECKS),1)
  LOCAL_CFLAGS   += -fsanitize=undefined -fno-sanitize-recover=undefined
  LOCAL_LDFLAGS  += -fsanitize=undefined
endif

include $(BUILD_SHARED_LIBRARY)
