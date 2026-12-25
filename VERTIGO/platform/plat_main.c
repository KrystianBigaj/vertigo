/*
    OpenGL port of the Vertigo flight simulator.
    Input queues, timer, screen setup and startup: what is the same on every
    system.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <stdarg.h>

#define QUEUE_SIZE 64

char allegro_error[256];
int  key_shifts;

static void (*close_hook)(void);
static void (*repaint_proc)(void);
static int  window_open, want_fullscreen, is_fullscreen;

/* ---------- Input state ---------- */

typedef struct KeyEvent { int key, shifts; } KeyEvent;

static KeyEvent     key_queue[QUEUE_SIZE];
static int          key_head, key_tail;
static MouseEvent   mouse_queue[QUEUE_SIZE];
static int          mouse_head, mouse_tail;
static int          mouse_px, mouse_py;                 /* Window pixels */
static int          mouse_sx, mouse_sy, mouse_buttons;  /* Screen pixels */
static int          range_x1, range_y1, range_x2 = 639, range_y2 = 479;
static int          gui_active, flight_active, flight_mouse, watching, waiting_for_key = 1;
static unsigned int last_pump;

static void push_key(int scancode, int ascii, int shifts)
{
  int next = (key_head + 1) % QUEUE_SIZE;
  if (next == key_tail) return;
  key_queue[key_head].key    = scancode << 8 | ascii;
  key_queue[key_head].shifts = shifts;
  key_head = next;
}

static void push_mouse(int type, int x, int y, int wheel)
{
  int next = (mouse_head + 1) % QUEUE_SIZE;
  if (!gui_active || next == mouse_tail) return;
  mouse_queue[mouse_head].type  = type;
  mouse_queue[mouse_head].x     = x;
  mouse_queue[mouse_head].y     = y;
  mouse_queue[mouse_head].wheel = wheel;
  mouse_head = next;
}

/* ---------- Geometry ---------- */

/* The 4:3 screen goes in the middle of the window, as large as possible */
void screen_transform(float *scale, float *offset_x, float *offset_y)
{
  int   w, h;
  float sx, sy;

  sys_window_size(&w, &h);
  if (w <= 0 || h <= 0) { w = SCREEN_W; h = SCREEN_H; }
  sx        = (float)w / SCREEN_W;
  sy        = (float)h / SCREEN_H;
  *scale    = sx < sy ? sx : sy;
  *offset_x = (w - SCREEN_W * *scale) / 2;
  *offset_y = (h - SCREEN_H * *scale) / 2;
}

float screen_margin_x(void)
{
  float scale, x, y;
  screen_transform(&scale, &x, &y);
  return x / scale;
}

float screen_margin_y(void)
{
  float scale, x, y;
  screen_transform(&scale, &x, &y);
  return y / scale;
}

static void draw_screen(void)
{
  Layer layers[2] = {{0}};
  int   w, h, n = 1;

  layers[0].bmp        = screen;
  layers[0].brightness = 1;
  screen_transform(&layers[0].scale, &layers[0].offset_x, &layers[0].offset_y);
#ifdef TOUCH_CONTROLS
  touch_update();
  touch_draw(layers + n++, flight_active, waiting_for_key, watching);
#endif
  sys_window_size(&w, &h);
  gl_present(layers, n, w, h);
}

void present_screen(void)
{
  draw_screen();
  pump_messages();
  poll_timers();
}

void set_repaint_proc(void (*proc)(void))
{
  repaint_proc = proc;
}

void repaint_event(void)
{
  if (!window_open) return;
  if (repaint_proc) repaint_proc();
  else if (screen)  draw_screen();
}

/* ---------- Mouse ---------- */

static int clamp(int value, int low, int high)
{
  return value < low ? low : value > high ? high : value;
}

void mouse_move_event(int px, int py)
{
  float scale, ox, oy;

  mouse_px = px;
  mouse_py = py;
  screen_transform(&scale, &ox, &oy);
  mouse_sx = clamp((int)((px - ox) / scale), range_x1, range_x2);
  mouse_sy = clamp((int)((py - oy) / scale), range_y1, range_y2);
}

void mouse_button_event(int button, int down, int x, int y)
{
  if (down) mouse_buttons |= button;
  else      mouse_buttons &= ~button;
  mouse_move_event(x, y);
  if (button == 1) push_mouse(down ? MOUSE_DOWN : MOUSE_UP, x, y, 0);
}

void mouse_wheel_event(int clicks)
{
  push_mouse(MOUSE_WHEEL, mouse_px, mouse_py, clicks);
}

void set_flight_input(int active, int use_mouse)
{
  flight_active = active;
  flight_mouse  = use_mouse;
  if (window_open) sys_set_cursor(!active, active && use_mouse);
#ifdef TOUCH_CONTROLS
  if (active) touch_begin_flight();
  else        touch_end_flight();
#endif
}

void set_watching(int active, int waiting)
{
  watching        = active;
  waiting_for_key = waiting;
}

void set_gui_input(int active)
{
  gui_active = active;
  if (TOUCH) mouse_buttons = 0;                      /* See finger_event() */
  mouse_head = mouse_tail = 0;
  key_head   = key_tail   = 0;
  if (active) set_flight_input(0, 0);
}

int next_mouse_event(MouseEvent *event)
{
  if (mouse_head == mouse_tail) return 0;
  *event     = mouse_queue[mouse_tail];
  mouse_tail = (mouse_tail + 1) % QUEUE_SIZE;
  return 1;
}

void mouse_window_pos(int *x, int *y)
{
  *x = mouse_px;
  *y = mouse_py;
}

/* The game may wait for the mouse in a loop, so keep the window alive */
static void pump_if_stale(void)
{
  if (sys_msec() - last_pump > 5) pump_messages();
}

int platform_mouse_x(void) { pump_if_stale(); return mouse_sx; }
int platform_mouse_y(void) { pump_if_stale(); return mouse_sy; }
int platform_mouse_b(void) { pump_if_stale(); return mouse_buttons; }

int install_mouse(void)
{
  return 3;
}

void set_mouse_range(int x1, int y1, int x2, int y2)
{
  range_x1 = x1;
  range_y1 = y1;
  range_x2 = x2;
  range_y2 = y2;
  mouse_move_event(mouse_px, mouse_py);
}

void position_mouse(int x, int y)
{
  float scale, ox, oy;
  int   px, py;

  screen_transform(&scale, &ox, &oy);
  px = (int)((x + 0.5f) * scale + ox);
  py = (int)((y + 0.5f) * scale + oy);
  mouse_move_event(px, py);
  mouse_sx = clamp(x, range_x1, range_x2);
  mouse_sy = clamp(y, range_y1, range_y2);
  if (window_open) sys_move_cursor(px, py);
}

/* ---------- Keyboard ---------- */

/* Only what the menus need: letters, digits and number punctuation */
static int key_to_ascii(int key)
{
  if (key >= KEY_A && key <= KEY_Z)         return 'a' + key - KEY_A;
  if (key >= KEY_0 && key <= KEY_9)         return '0' + key - KEY_0;
  if (key >= KEY_0_PAD && key <= KEY_9_PAD) return '0' + key - KEY_0_PAD;
  switch (key) {
    case KEY_BACKSPACE: return '\b';
    case KEY_TAB:       return '\t';
    case KEY_ENTER:     return '\r';
    case KEY_ESC:       return 27;
    case KEY_SPACE:     return ' ';
    case KEY_MINUS:
    case KEY_MINUS_PAD: return '-';
    case KEY_COMMA:
    case KEY_STOP:
    case KEY_DEL_PAD:   return '.';
  }
  return 0;
}

void key_event(int key, int shifts)
{
  push_key(key, key_to_ascii(key), shifts);
}

int install_keyboard(void)
{
  return 0;
}

int keypressed(void)
{
  pump_messages();
  return key_head != key_tail;
}

int readkey(void)
{
  int key;

  while (!keypressed()) rest(5);
  key        = key_queue[key_tail].key;
  key_shifts = key_queue[key_tail].shifts;
  key_tail   = (key_tail + 1) % QUEUE_SIZE;
  return key;
}

/* ---------- Fingers ---------- */

#ifdef TOUCH_CONTROLS
void finger_event(int finger, int phase, int x, int y)
{
  /* A finger belongs to what was on the screen when it was put down. The one that
     opens the menu must not press something there too when it is lifted. */
  enum { NOTHING, MENU, FLIGHT, WATCH, PROMPT };
  static int owner[MAX_FINGERS], menu_finger;
  int        now = gui_active ? MENU : flight_active ? FLIGHT : watching ? WATCH : PROMPT;

  if (finger < 0 || finger >= MAX_FINGERS) return;
  if (phase == FINGER_DOWN) {
    owner[finger] = now;
    if (now == MENU) {
      if (mouse_buttons) owner[finger] = NOTHING;    /* One at a time */
      else               menu_finger = finger;
    }
  }

  if (owner[finger] == now) {
    switch (now) {
    case MENU:                                       /* The finger is the mouse */
      if (finger != menu_finger)     break;
      if (phase == FINGER_MOVE) mouse_move_event(x, y);
      else                      mouse_button_event(1, phase == FINGER_DOWN, x, y);
      break;
    case FLIGHT:
      touch_finger(finger, phase, (float)x, (float)y);
      break;
    case WATCH:
      touch_view_finger(finger, phase, (float)x, (float)y);
      break;
    case PROMPT:                                     /* "Press a key" */
      if (phase == FINGER_UP) key_event(KEY_SPACE, 0);
      break;
    }
  }
  if (phase == FINGER_UP) owner[finger] = NOTHING;
}

int is_flying(void)
{
  return flight_active;
}

void back_event(void)
{
  if (!gui_active && !flight_active) key_event(KEY_SPACE, 0);      /* First end the pause */
  key_event(KEY_ESC, 0);
}
#endif

/* ---------- Timer ---------- */

static void (*timer_proc)(void);
static double timer_step, timer_last;                /* Seconds */

/* The game counts milliseconds in a timer callback. Everything runs in one
   thread here, so the callback catches up whenever the game shows a frame,
   sleeps or waits for input. */
void poll_timers(void)
{
  int ticks;

  if (!timer_proc) return;
  if (sys_seconds() - timer_last > 250 * timer_step) {
    timer_last = sys_seconds();      /* The window was being dragged, or similar */
    return;
  }
  ticks = (int)((sys_seconds() - timer_last) / timer_step);
  timer_last += ticks * timer_step;
  while (ticks-- > 0) timer_proc();
}

int install_timer(void)
{
  return 0;
}

int install_int(void (*proc)(void), int msec)
{
  timer_step = msec / 1000.0;
  timer_last = sys_seconds();
  timer_proc = proc;
  return 0;
}

void rest(int msec)
{
  unsigned int start = sys_msec();

  do {
    pump_messages();
    sys_sleep(1);
    poll_timers();
  } while (sys_msec() - start < (unsigned int)msec);
}

/* ---------- Window ---------- */

void pump_messages(void)
{
  last_pump = sys_msec();
  if (window_open) sys_pump();
}

void set_fullscreen(int on)
{
  want_fullscreen = on;
  if (!window_open || on == is_fullscreen) return;
  is_fullscreen = on;
  sys_set_fullscreen(on);
}

void toggle_fullscreen(void)
{
  set_fullscreen(!is_fullscreen);
}

void focus_event(int gained)
{
  if (gained) return;
  mouse_buttons = 0;
  if (flight_active) push_key(KEY_P, 'p', 0);        /* Pause */
}

void close_event(void)
{
  if (close_hook) close_hook();
}

void set_window_close_hook(void (*proc)(void))
{
  close_hook = proc;
}

static int open_main_window(void)
{
  if (window_open) return 1;
  if (!sys_open_window()) return 0;
  if (!gl_init()) {
    sys_close_window();
    return 0;
  }
  window_open = 1;
  sys_show_window();
  if (want_fullscreen) set_fullscreen(1);
  return 1;
}

void set_color_depth(int depth)
{
  (void)depth;
}

void request_refresh_rate(int rate)
{
  (void)rate;
}

/* The game picks a coordinate system here. The window keeps its size. */
int set_gfx_mode(int card, int w, int h, int v_w, int v_h)
{
  (void)v_w;
  (void)v_h;
  if (card == GFX_TEXT) return 0;
  if (!open_main_window()) return -1;

  SCREEN_W = w;
  SCREEN_H = h;
  destroy_bitmap(screen);
  screen = create_bitmap(w, h);
  if (!screen) return -1;
  set_palette(default_palette);
  set_mouse_range(0, 0, w - 1, h - 1);
  return 0;
}

/* ---------- Startup and shutdown ---------- */

static int enter_if_game_directory(const char *path)
{
  char probe[1100];

  snprintf(probe, sizeof(probe), "%s/objects/objects.dat", path);
  return access(probe, 0) == 0 && chdir(path) == 0;
}

/* The game reads its files relative to the current directory. Look for them
   next to the program, and in the directories above it when it is started
   from the build directory. */
static void find_game_directory(void)
{
  char path[1000], sub[1040];
  int  level;

  if (enter_if_game_directory(".")) return;
  sys_program_directory(path, sizeof(path));

  for (level = 0; level < 6 && path[0]; level++) {
    char *slash = strrchr(path, '/');

    snprintf(sub, sizeof(sub), "%s/VERTIGO", path);
    if (enter_if_game_directory(path) || enter_if_game_directory(sub)) return;
    if (!slash) return;
    *slash = 0;
  }
}

int allegro_init(void)
{
  if (!sys_init()) return -1;
  find_game_directory();
  init_joystick_defaults();
  return 0;
}

void allegro_exit(void)
{
  shutdown_sound();
  if (window_open) {
    gl_shutdown();
    free_gfx();
    window_open = 0;
    sys_close_window();
    timer_proc = NULL;
    key_head   = key_tail = 0;
  }
  sys_shutdown();
}

void allegro_message(const char *format, ...)
{
  char    text[1024];
  va_list args;

  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  sys_message(text);
}
