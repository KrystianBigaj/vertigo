/*
    OpenGL port of the Vertigo flight simulator.
    Shared between the plat_*.c files, not for use by the game itself.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef PLAT_INTERNAL_H
#define PLAT_INTERNAL_H

#include "djgpp_compat.h"
#include "allegro.h"

#ifdef _WIN32
#  define strcasecmp _stricmp
#else
#  include <strings.h>
#endif

/* ---------- plat_gfx.c ---------- */

/* Colors below 256 are palette indices, resolved when the frame is shown */
#define COLOR_IS_RGB   0x01000000

/* The bits above hold the transparency, so that 0 is opaque: what makecol() gives */
#define SEE_THROUGH(color, percent) ((int)((color) | (unsigned int)((percent) * 127 / 100) << 25))

/* Without COLOR_IS_RGB: what makelight() gives */
#define COLOR_IS_LIGHT 0x02000000

/* Both need blending */
#define SHOWS_BACKGROUND(color) ((unsigned int)(color) >> 25 != 0)

typedef struct Vertex {
  float        x, y;
  unsigned int color;
} Vertex;

struct BITMAP {
  int     w, h;
  int     is_page;                   /* Screen sized: backgrounds fill the margins too */
  Vertex *vertices;                  /* Three per triangle */
  int     count, capacity;
  int     blend_from, blend_to;      /* All vertices that show the background are between these */
};

void         reset_bitmap(BITMAP *bmp);
unsigned int resolve_color(unsigned int color);     /* To 0xAABBGGRR, multiplied by alpha */
void         free_gfx(void);

/* ---------- plat_gl.c ---------- */

typedef struct Layer {
  const BITMAP *bmp;
  float         scale, offset_x, offset_y;          /* To window pixels */
  float         brightness;
} Layer;

int  gl_init(void);                                 /* The context has to be current. Again if it was lost. */
void gl_shutdown(void);
void gl_present(const Layer *layers, int nlayers, int width, int height);

/* ---------- plat_main.c ---------- */

typedef struct MouseEvent {
  enum { MOUSE_DOWN, MOUSE_UP, MOUSE_WHEEL } type;
  int  x, y;                                        /* Window pixels */
  int  wheel;
} MouseEvent;

void pump_messages(void);
void poll_timers(void);
void screen_transform(float *scale, float *offset_x, float *offset_y);
void present_screen(void);

/* What to call when the window has to be redrawn. NULL shows the last frame. */
void set_repaint_proc(void (*proc)(void));

/* While the GUI is active, mouse events are queued and the cursor is shown */
void set_gui_input(int active);
int  next_mouse_event(MouseEvent *event);
void mouse_window_pos(int *x, int *y);

/* What the system layer reports, from within sys_pump() */
void key_event(int key, int shifts);                /* KEY_*, KB_*_FLAG */
void mouse_move_event(int x, int y);                /* Window pixels */
void mouse_button_event(int button, int down, int x, int y);   /* 1 left, 2 right */
void mouse_wheel_event(int clicks);
void focus_event(int gained);
void close_event(void);
void repaint_event(void);
void toggle_fullscreen(void);

/* Phones and tablets have no keyboard or mouse. The menus are larger there, and
   work with fingers. plat_touch.c adds a stick, a throttle and buttons. */
#ifdef TOUCH_CONTROLS
#  define TOUCH 1

#  define MAX_FINGERS 10
enum { FINGER_DOWN, FINGER_MOVE, FINGER_UP };
void finger_event(int finger, int phase, int x, int y);        /* Window pixels */
void back_event(void);                              /* The back button of Android */
int  is_flying(void);                               /* And not in a menu or a pause */

/* ---------- plat_touch.c ---------- */

void touch_begin_flight(void);
void touch_end_flight(void);                        /* Also for a pause: lets go of everything */
void touch_finger(int finger, int phase, float x, float y);
void touch_view_finger(int finger, int phase, float x, float y);
void touch_update(void);                            /* Once for each frame */
void touch_draw(Layer *layer, int flying, int waiting, int watching);
void touch_next_view(void);
void touch_move_throttle(float change);             /* Of the full range */

/* ---------- The system layer, on systems with a touch screen ---------- */

float sys_pixels_per_dp(void);                      /* There are 160 dp to an inch */
void  sys_safe_area(int *left, int *top, int *right, int *bottom);   /* Margins, in pixels */
void  sys_leave_to_background(void);

/* Where "up" is, as a vector on the screen: to the right, up, towards the player.
   Returns 0 if there is no sensor. */
int   sys_read_tilt(float up[3]);
void  sys_enable_tilt(int on);
#else
#  define TOUCH 0
#endif

/* ---------- plat_sound.c ---------- */

#define OUTPUT_RATE 44100
extern int output_rate;                             /* sys_open_sound() may change it */

/* Called by the system layer, holding the sound lock: 16 bit stereo */
void mix_audio(short *out, int frames);
void shutdown_sound(void);

/* ---------- plat_joystick.c ---------- */

typedef struct JoystickState {
  float x, y, rudder, throttle;                     /* -1 to 1 */
  int   has_rudder, has_throttle;
  int   buttons;                                    /* One bit for each */
} JoystickState;

void init_joystick_defaults(void);

#ifdef TOUCH_CONTROLS
void touch_read_joystick(JoystickState *state);     /* In plat_touch.c */
#endif

/* ---------- The system layer: plat_win32.c, plat_sdl.c or plat_android.c ---------- */

int          sys_init(void);
void         sys_shutdown(void);
void         sys_program_directory(char *path, int size);
void         sys_message(const char *text);

unsigned int sys_msec(void);                        /* Starts again from 0 at 2^32 */
double       sys_seconds(void);                     /* Precise */
void         sys_sleep(int msec);

/* Opens a hidden window with an OpenGL 3.3 core context, or OpenGL ES 3.0.
   Returns 0 with a reason in allegro_error if that fails. */
int          sys_open_window(void);
void         sys_show_window(void);
void         sys_close_window(void);
void         sys_pump(void);
void         sys_window_size(int *w, int *h);       /* Pixels */
void         sys_set_fullscreen(int on);
void         sys_set_cursor(int visible, int confined);
void         sys_move_cursor(int x, int y);

void        *sys_gl_function(const char *name);
void         sys_swap_buffers(void);
void         sys_swap_interval(int interval);
int          sys_refresh_rate(void);                /* Of the monitor with the window, 0 if unknown */

int          sys_open_sound(void);                  /* As sys_open_window */
void         sys_close_sound(void);
void         sys_lock_sound(void);
void         sys_unlock_sound(void);
extern const char sys_sound_name[], sys_sound_description[];

int          sys_read_joystick(JoystickState *state);   /* 0 if there is none */

#endif
