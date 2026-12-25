/*
    OpenGL port of the Vertigo flight simulator.

    This is NOT the Allegro library. It declares the small part of the
    Allegro 4 API that Vertigo uses, implemented by the plat_*.c files in this
    directory on top of OpenGL and Win32, SDL 2 or the Android NDK.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef PLATFORM_ALLEGRO_H
#define PLATFORM_ALLEGRO_H

#ifndef TRUE
#  define TRUE  -1
#  define FALSE 0
#endif

/* ---------- Setup ---------- */

extern char allegro_error[256];

int  allegro_init(void);
void allegro_exit(void);
void allegro_message(const char *format, ...);
#define END_OF_MAIN()

/* Called when the user closes the window */
void set_window_close_hook(void (*proc)(void));

/* Port specific: start in borderless fullscreen (Alt+Enter toggles) */
void set_fullscreen(int on);

/* Port specific: while active, the cursor is hidden and kept inside the
   window, and losing focus pauses the game */
void set_flight_input(int active, int use_mouse);

/* ---------- Timer ---------- */

int  install_timer(void);
int  install_int(void (*proc)(void), int msec);
void rest(int msec);

/* ---------- Graphics ---------- */

typedef struct RGB { unsigned char r, g, b, filler; } RGB;   /* 0-63 each */
typedef RGB PALETTE[256];
typedef struct BITMAP BITMAP;
typedef struct FONT FONT;
typedef int fixed;                                           /* 16.16 */

#define GFX_AUTODETECT 0
#define GFX_SAFE       1
#define GFX_TEXT      -1

extern PALETTE default_palette;
extern BITMAP *screen;
extern FONT   *font;
extern int     platform_screen_w, platform_screen_h;

#define SCREEN_W platform_screen_w
#define SCREEN_H platform_screen_h

void set_color_depth(int depth);
void request_refresh_rate(int rate);
int  set_gfx_mode(int card, int w, int h, int v_w, int v_h);
void set_palette(const PALETTE pal);

/* A palette index (0-255) or the result of makecol() is a valid color */
int  makecol(int r, int g, int b);
int  makeacol(int r, int g, int b, int a);                   /* a: 0 is invisible, 255 opaque */

/* Port specific: the light of a flame. It is added to what is behind it, so black is
   invisible, but bright light also hides a part of that. */
int  makelight(int r, int g, int b);

/* How far the window shows past the edge of the 4:3 screen, in screen pixels.
   The outside view is drawn there too, so it fills a widescreen window. */
float screen_margin_x(void);
float screen_margin_y(void);

/* The player looks at what is left after a crash. On a touch screen, one finger turns the
   view, two change the distance, and a tap is the space key. That is explained on the
   screen when the game waits for it. */
void set_watching(int active, int waiting);

BITMAP *create_bitmap(int w, int h);
void destroy_bitmap(BITMAP *bmp);

/* Bitmaps hold a list of triangles, not pixels, so coordinates are not
   rounded and everything stays sharp when scaled to the window. */
void clear_to_color(BITMAP *bmp, int color);
void blit(BITMAP *src, BITMAP *dst, float sx, float sy, float dx, float dy, float w, float h);
void putpixel(BITMAP *bmp, float x, float y, int color);
void line(BITMAP *bmp, float x1, float y1, float x2, float y2, int color);
void rect(BITMAP *bmp, float x1, float y1, float x2, float y2, int color);
void rectfill(BITMAP *bmp, float x1, float y1, float x2, float y2, int color);
void circle(BITMAP *bmp, float x, float y, float radius, int color);
void circlefill(BITMAP *bmp, float x, float y, float radius, int color);
void arc(BITMAP *bmp, float x, float y, fixed ang1, fixed ang2, float radius, int color);
void polygon(BITMAP *bmp, int vertices, const float *points, int color);

/* Port specific: a color for each corner, blending into each other. It is divided into
   triangles that all have the first corner, so that may be in the middle of the others.
   Not with palette indices. */
void shaded_polygon(BITMAP *bmp, int vertices, const float *points, const int *colors);

int  text_mode(int mode);
int  text_length(const FONT *f, const char *str);
int  text_height(const FONT *f);
void textout(BITMAP *bmp, const FONT *f, const char *str, float x, float y, int color);
void textprintf(BITMAP *bmp, const FONT *f, float x, float y, int color, const char *format, ...);

#define ftofix(x) ((fixed)((x)*65536.0))

/* ---------- Data files ---------- */

typedef struct DATAFILE {
  void *dat;
  int   type;
  long  size;
  char  name[32];
} DATAFILE;

DATAFILE *load_datafile(const char *filename);
void      unload_datafile(DATAFILE *dat);
DATAFILE *find_datafile_object(const DATAFILE *dat, const char *name);

/* ---------- Keyboard ---------- */

enum {
  KEY_A = 1, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J,
  KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T,
  KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
  KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
  KEY_0_PAD, KEY_1_PAD, KEY_2_PAD, KEY_3_PAD, KEY_4_PAD,
  KEY_5_PAD, KEY_6_PAD, KEY_7_PAD, KEY_8_PAD, KEY_9_PAD,
  KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
  KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
  KEY_ESC, KEY_MINUS, KEY_BACKSPACE, KEY_TAB, KEY_ENTER, KEY_SPACE,
  KEY_COMMA, KEY_STOP, KEY_INSERT, KEY_DEL, KEY_HOME, KEY_END,
  KEY_PGUP, KEY_PGDN, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
  KEY_SLASH_PAD, KEY_ASTERISK, KEY_MINUS_PAD, KEY_PLUS_PAD, KEY_DEL_PAD,
  KEY_OTHER
};

#define KB_SHIFT_FLAG 0x0001
#define KB_CTRL_FLAG  0x0002
#define KB_ALT_FLAG   0x0004

extern int key_shifts;       /* As it was when the key from readkey() was hit */

int install_keyboard(void);
int keypressed(void);
int readkey(void);           /* Scan code << 8 | ASCII */

/* ---------- Mouse ---------- */

int platform_mouse_x(void);
int platform_mouse_y(void);
int platform_mouse_b(void);
#define mouse_x platform_mouse_x()
#define mouse_y platform_mouse_y()
#define mouse_b platform_mouse_b()

int  install_mouse(void);
void set_mouse_range(int x1, int y1, int x2, int y2);
void position_mouse(int x, int y);

/* ---------- Sound ---------- */

typedef struct SAMPLE SAMPLE;
typedef struct DIGI_DRIVER { const char *name, *desc; } DIGI_DRIVER;
extern DIGI_DRIVER *digi_driver;

int     install_sound(int digi, int midi, const char *cfg_path);
SAMPLE *load_sample(const char *filename);
void    destroy_sample(SAMPLE *spl);
int     play_sample(SAMPLE *spl, int vol, int pan, int freq, int loop);
void    adjust_sample(SAMPLE *spl, int vol, int pan, int freq, int loop);
void    stop_sample(SAMPLE *spl);

#endif
