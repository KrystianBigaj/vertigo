/*
    Windows/OpenGL port of the Vertigo flight simulator.
    Shared between the plat_*.c files, not for use by the game itself.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef PLAT_INTERNAL_H
#define PLAT_INTERNAL_H

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define BITMAP  WindowsBitmap         /* Names that Allegro or CGUI use too */
#define EndMenu WindowsEndMenu
#include <windows.h>
#undef BITMAP
#undef EndMenu
#undef TRUE
#undef FALSE

#include "djgpp_compat.h"
#include "allegro.h"

/* ---------- plat_gfx.c ---------- */

/* Colors below 256 are palette indices, resolved when the frame is shown */
#define COLOR_IS_RGB 0x01000000

typedef struct Vertex {
  float        x, y;
  unsigned int color;
} Vertex;

struct BITMAP {
  int     w, h;
  int     is_page;                   /* Screen sized: backgrounds fill the margins too */
  Vertex *vertices;                  /* Three per triangle */
  int     count, capacity;
};

void         reset_bitmap(BITMAP *bmp);
unsigned int resolve_color(unsigned int color);     /* To 0xAABBGGRR */
void         free_gfx(void);

/* ---------- plat_gl.c ---------- */

typedef struct Layer {
  const BITMAP *bmp;
  float         scale, offset_x, offset_y;          /* To window pixels */
  float         brightness;
} Layer;

int  gl_init(HWND window);
void gl_shutdown(void);
void gl_present(const Layer *layers, int nlayers, int width, int height);

/* ---------- plat_window.c ---------- */

extern HWND main_window;

typedef struct MouseEvent {
  enum { MOUSE_DOWN, MOUSE_UP, MOUSE_WHEEL } type;
  int  x, y;                                        /* Window pixels */
  int  wheel;
} MouseEvent;

int  open_main_window(void);
void pump_messages(void);
void poll_timers(void);
void window_size(int *w, int *h);
void screen_transform(float *scale, float *offset_x, float *offset_y);
void present_screen(void);

/* What to call when Windows wants the window redrawn. NULL shows the last frame. */
void set_repaint_proc(void (*proc)(void));

/* While the GUI is active, mouse events are queued and the cursor is shown */
void set_gui_input(int active);
int  next_mouse_event(MouseEvent *event);
void mouse_window_pos(int *x, int *y);

/* ---------- plat_sound.c ---------- */

void shutdown_sound(void);

/* ---------- plat_joystick.c ---------- */

void init_joystick_defaults(void);

#endif
