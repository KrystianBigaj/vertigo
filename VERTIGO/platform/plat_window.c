/*
    Windows/OpenGL port of the Vertigo flight simulator.
    Window, keyboard, mouse and timer.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <direct.h>
#include <mmsystem.h>
#include <stdarg.h>
#include <stdio.h>
#include <windowsx.h>

#define WINDOW_CLASS "VertigoWindow"
#define QUEUE_SIZE   64

HWND main_window;
char allegro_error[256];
int  key_shifts;

static void (*close_hook)(void);
static void (*repaint_proc)(void);
static int  want_fullscreen, is_fullscreen;
static WINDOWPLACEMENT windowed_placement = { sizeof(WINDOWPLACEMENT) };

/* ---------- Input state ---------- */

typedef struct KeyEvent { int key, shifts; } KeyEvent;

static KeyEvent   key_queue[QUEUE_SIZE];
static int        key_head, key_tail;
static MouseEvent mouse_queue[QUEUE_SIZE];
static int        mouse_head, mouse_tail;
static int        shift_state;
static int        mouse_px, mouse_py;                 /* Window pixels */
static int        mouse_sx, mouse_sy, mouse_buttons;  /* Screen pixels */
static int        range_x1, range_y1, range_x2 = 639, range_y2 = 479;
static int        gui_active, flight_active, flight_mouse;
static DWORD      last_pump;

static int has_focus(void)
{
  return main_window && GetForegroundWindow() == main_window;
}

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

void window_size(int *w, int *h)
{
  RECT r = {0};
  if (main_window) GetClientRect(main_window, &r);
  *w = r.right;
  *h = r.bottom;
}

/* The 4:3 screen goes in the middle of the window, as large as possible */
void screen_transform(float *scale, float *offset_x, float *offset_y)
{
  int   w, h;
  float sx, sy;

  window_size(&w, &h);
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
  Layer layer;
  int   w, h;

  layer.bmp        = screen;
  layer.brightness = 1;
  screen_transform(&layer.scale, &layer.offset_x, &layer.offset_y);
  window_size(&w, &h);
  gl_present(&layer, 1, w, h);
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

/* ---------- Mouse ---------- */

static int clamp(int value, int low, int high)
{
  return value < low ? low : value > high ? high : value;
}

static void update_mouse(int px, int py)
{
  float scale, ox, oy;

  mouse_px = px;
  mouse_py = py;
  screen_transform(&scale, &ox, &oy);
  mouse_sx = clamp((int)((px - ox) / scale), range_x1, range_x2);
  mouse_sy = clamp((int)((py - oy) / scale), range_y1, range_y2);
}

static void update_cursor_clip(void)
{
  if (flight_active && flight_mouse && has_focus()) {
    RECT r;
    GetClientRect(main_window, &r);
    MapWindowPoints(main_window, NULL, (POINT *)&r, 2);
    ClipCursor(&r);
  }
  else ClipCursor(NULL);
}

void set_flight_input(int active, int use_mouse)
{
  flight_active = active;
  flight_mouse  = use_mouse;
  update_cursor_clip();
  if (main_window) PostMessage(main_window, WM_SETCURSOR, (WPARAM)main_window, HTCLIENT);
}

void set_gui_input(int active)
{
  gui_active = active;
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
  if (timeGetTime() - last_pump > 5) pump_messages();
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
  update_mouse(mouse_px, mouse_py);
}

void position_mouse(int x, int y)
{
  float scale, ox, oy;
  POINT p;

  screen_transform(&scale, &ox, &oy);
  p.x = (int)((x + 0.5f) * scale + ox);
  p.y = (int)((y + 0.5f) * scale + oy);
  update_mouse(p.x, p.y);
  mouse_sx = clamp(x, range_x1, range_x2);
  mouse_sy = clamp(y, range_y1, range_y2);
  if (has_focus()) {
    ClientToScreen(main_window, &p);
    SetCursorPos(p.x, p.y);
  }
}

/* ---------- Keyboard ---------- */

static int translate_key(WPARAM vk, LPARAM lparam)
{
  int scan     = (int)(lparam >> 16) & 0xFF;
  int extended = (lparam >> 24) & 1;

  if (!extended) {
    /* The numeric pad, whatever the state of Num Lock */
    switch (scan) {
      case 0x47: return KEY_7_PAD;
      case 0x48: return KEY_8_PAD;
      case 0x49: return KEY_9_PAD;
      case 0x4B: return KEY_4_PAD;
      case 0x4C: return KEY_5_PAD;
      case 0x4D: return KEY_6_PAD;
      case 0x4F: return KEY_1_PAD;
      case 0x50: return KEY_2_PAD;
      case 0x51: return KEY_3_PAD;
      case 0x52: return KEY_0_PAD;
      case 0x53: return KEY_DEL_PAD;
    }
  }
  if (vk >= 'A' && vk <= 'Z')         return KEY_A + (int)(vk - 'A');
  if (vk >= '0' && vk <= '9')         return KEY_0 + (int)(vk - '0');
  if (vk >= VK_F1 && vk <= VK_F12)    return KEY_F1 + (int)(vk - VK_F1);

  switch (vk) {
    case VK_ESCAPE:     return KEY_ESC;
    case VK_BACK:       return KEY_BACKSPACE;
    case VK_TAB:        return KEY_TAB;
    case VK_RETURN:     return KEY_ENTER;
    case VK_SPACE:      return KEY_SPACE;
    case VK_INSERT:     return KEY_INSERT;
    case VK_DELETE:     return KEY_DEL;
    case VK_HOME:       return KEY_HOME;
    case VK_END:        return KEY_END;
    case VK_PRIOR:      return KEY_PGUP;
    case VK_NEXT:       return KEY_PGDN;
    case VK_LEFT:       return KEY_LEFT;
    case VK_RIGHT:      return KEY_RIGHT;
    case VK_UP:         return KEY_UP;
    case VK_DOWN:       return KEY_DOWN;
    case VK_DIVIDE:     return KEY_SLASH_PAD;
    case VK_MULTIPLY:   return KEY_ASTERISK;
    case VK_SUBTRACT:   return KEY_MINUS_PAD;
    case VK_ADD:        return KEY_PLUS_PAD;
    case VK_OEM_MINUS:  return KEY_MINUS;
    case VK_OEM_COMMA:  return KEY_COMMA;
    case VK_OEM_PERIOD: return KEY_STOP;
  }
  return KEY_OTHER;
}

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

/* ---------- Timer ---------- */

static void (*timer_proc)(void);
static int  timer_msec = 1;
static LONGLONG timer_frequency, timer_last;

/* The game counts milliseconds in a timer callback. Everything runs in one
   thread here, so the callback catches up whenever the game shows a frame,
   sleeps or waits for input. */
void poll_timers(void)
{
  LARGE_INTEGER now;
  LONGLONG      step, ticks;

  if (!timer_proc) return;
  QueryPerformanceCounter(&now);
  step  = timer_frequency * timer_msec / 1000;
  ticks = (now.QuadPart - timer_last) / step;
  timer_last += ticks * step;
  if (ticks > 250) ticks = 0;        /* The window was being dragged, or similar */
  while (ticks-- > 0) timer_proc();
}

int install_timer(void)
{
  return 0;
}

int install_int(void (*proc)(void), int msec)
{
  LARGE_INTEGER t;

  QueryPerformanceFrequency(&t);
  timer_frequency = t.QuadPart;
  QueryPerformanceCounter(&t);
  timer_last = t.QuadPart;
  timer_msec = msec;
  timer_proc = proc;
  return 0;
}

void rest(int msec)
{
  DWORD start = timeGetTime();

  do {
    pump_messages();
    Sleep(1);
    poll_timers();
  } while (timeGetTime() - start < (DWORD)msec);
}

/* ---------- Window ---------- */

static void apply_fullscreen(int on)
{
  DWORD style = GetWindowLong(main_window, GWL_STYLE);

  if (on == is_fullscreen) return;
  is_fullscreen = on;
  if (on) {
    MONITORINFO mi = { sizeof(mi) };
    GetWindowPlacement(main_window, &windowed_placement);
    GetMonitorInfo(MonitorFromWindow(main_window, MONITOR_DEFAULTTONEAREST), &mi);
    SetWindowLong(main_window, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
    /* One line more than the monitor has. Some drivers take over the screen when
       an OpenGL window fits it exactly, and then Alt+Tab and screenshots fail. */
    SetWindowPos(main_window, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top + 1,
                 SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
  }
  else {
    SetWindowLong(main_window, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
    SetWindowPlacement(main_window, &windowed_placement);
    SetWindowPos(main_window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                 | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
  }
  update_cursor_clip();
}

void set_fullscreen(int on)
{
  want_fullscreen = on;
  if (main_window) apply_fullscreen(on);
}

static int shift_flag(WPARAM vk)
{
  switch (vk) {
    case VK_SHIFT:   return KB_SHIFT_FLAG;
    case VK_CONTROL: return KB_CTRL_FLAG;
    case VK_MENU:    return KB_ALT_FLAG;
  }
  return 0;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
  switch (message) {

  case WM_CLOSE:
    if (close_hook) close_hook();
    return 0;

  case WM_ERASEBKGND:
    return 1;

  case WM_PAINT:
    ValidateRect(window, NULL);
    if (repaint_proc) repaint_proc();
    else if (screen)  draw_screen();
    return 0;

  case WM_SYSKEYDOWN:
    if (wparam == VK_F4 && (shift_state & KB_ALT_FLAG)) break;    /* Alt+F4 closes the window */
    if (wparam == VK_RETURN) {
      if (!(lparam & 0x40000000)) set_fullscreen(!is_fullscreen);
      return 0;
    }
    /* Fall through: F10, or a key together with Alt */
  case WM_KEYDOWN: {
    int flag = shift_flag(wparam);
    int key;

    if (flag) {
      shift_state |= flag;
      return 0;
    }
    key = translate_key(wparam, lparam);
    push_key(key, key_to_ascii(key), shift_state);
    return 0;
  }

  case WM_KEYUP:
  case WM_SYSKEYUP:
    shift_state &= ~shift_flag(wparam);
    return 0;

  case WM_SYSCHAR:
    return 0;                                        /* No beep */

  case WM_SYSCOMMAND:
    if ((wparam & 0xFFF0) == SC_KEYMENU) return 0;   /* Alt must not open the window menu */
    break;

  case WM_MOUSEMOVE:
    update_mouse(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
    return 0;

  case WM_LBUTTONDOWN:
  case WM_LBUTTONDBLCLK:
  case WM_RBUTTONDOWN:
  case WM_RBUTTONDBLCLK: {
    int left = message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK;
    SetCapture(window);
    mouse_buttons |= left ? 1 : 2;
    update_mouse(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
    if (left) push_mouse(MOUSE_DOWN, mouse_px, mouse_py, 0);
    return 0;
  }

  case WM_LBUTTONUP:
  case WM_RBUTTONUP:
    mouse_buttons &= message == WM_LBUTTONUP ? ~1 : ~2;
    if (!mouse_buttons) ReleaseCapture();
    update_mouse(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
    if (message == WM_LBUTTONUP) push_mouse(MOUSE_UP, mouse_px, mouse_py, 0);
    return 0;

  case WM_MOUSEWHEEL:
    push_mouse(MOUSE_WHEEL, mouse_px, mouse_py, GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA);
    return 0;

  case WM_SETCURSOR:
    if (LOWORD(lparam) == HTCLIENT) {
      SetCursor(flight_active ? NULL : LoadCursor(NULL, IDC_ARROW));
      return 1;
    }
    break;

  case WM_SETFOCUS:
  case WM_SIZE:
  case WM_MOVE:
    update_cursor_clip();
    break;

  case WM_KILLFOCUS:
    shift_state   = 0;
    mouse_buttons = 0;
    ClipCursor(NULL);
    if (flight_active) push_key(KEY_P, 'p', 0);      /* Pause */
    break;

  case WM_DPICHANGED: {
    const RECT *r = (const RECT *)lparam;
    SetWindowPos(window, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    return 0;
  }
  }
  return DefWindowProc(window, message, wparam, lparam);
}

void pump_messages(void)
{
  MSG msg;

  last_pump = timeGetTime();
  while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }
}

int open_main_window(void)
{
  WNDCLASS    wc = {0};
  RECT        work, r;
  int         w, h;
  const DWORD style = WS_OVERLAPPEDWINDOW;

  if (main_window) return 1;

  wc.style         = CS_OWNDC | CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc   = window_proc;
  wc.hInstance     = GetModuleHandle(NULL);
  wc.hIcon         = LoadIcon(wc.hInstance, MAKEINTRESOURCE(1));
  wc.lpszClassName = WINDOW_CLASS;
  RegisterClass(&wc);

  /* 16:9, three quarters of the height of the desktop */
  SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
  h = (work.bottom - work.top) * 3 / 4;
  w = h * 16 / 9;
  if (w > work.right - work.left) w = work.right - work.left;
  SetRect(&r, 0, 0, w, h);
  AdjustWindowRect(&r, style, 0);
  w = r.right - r.left;
  h = r.bottom - r.top;

  main_window = CreateWindow(WINDOW_CLASS, "Vertigo", style,
                             work.left + (work.right - work.left - w) / 2,
                             work.top + (work.bottom - work.top - h) / 2,
                             w, h, NULL, NULL, wc.hInstance, NULL);
  if (!main_window) {
    snprintf(allegro_error, sizeof(allegro_error), "Cannot create a window.");
    return 0;
  }
  if (!gl_init(main_window)) {
    DestroyWindow(main_window);
    main_window = NULL;
    return 0;
  }
  ShowWindow(main_window, SW_SHOWDEFAULT);
  SetForegroundWindow(main_window);
  if (want_fullscreen) apply_fullscreen(1);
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

void set_window_close_hook(void (*proc)(void))
{
  close_hook = proc;
}

/* ---------- Startup and shutdown ---------- */

/* The game reads its files relative to the current directory. Look for them
   next to the program, and in the directories above it when it is started
   from the build directory. */
static void find_game_directory(void)
{
  char path[MAX_PATH];
  int  level;

  if (GetFileAttributes("objects\\objects.dat") != INVALID_FILE_ATTRIBUTES) return;
  GetModuleFileName(NULL, path, sizeof(path));

  for (level = 0; level < 6; level++) {
    char *slash = strrchr(path, '\\');
    char  probe[MAX_PATH + 40];

    if (!slash) break;
    *slash = 0;
    snprintf(probe, sizeof(probe), "%s\\objects\\objects.dat", path);
    if (GetFileAttributes(probe) != INVALID_FILE_ATTRIBUTES) {
      SetCurrentDirectory(path);
      return;
    }
    snprintf(probe, sizeof(probe), "%s\\VERTIGO\\objects\\objects.dat", path);
    if (GetFileAttributes(probe) != INVALID_FILE_ATTRIBUTES) {
      snprintf(probe, sizeof(probe), "%s\\VERTIGO", path);
      SetCurrentDirectory(probe);
      return;
    }
  }
}

int allegro_init(void)
{
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  timeBeginPeriod(1);
  find_game_directory();
  init_joystick_defaults();
  return 0;
}

void allegro_exit(void)
{
  if (!main_window) return;
  ClipCursor(NULL);
  shutdown_sound();
  gl_shutdown();
  free_gfx();
  DestroyWindow(main_window);
  main_window = NULL;
  timer_proc  = NULL;
  key_head = key_tail = 0;
  timeEndPeriod(1);
}

void allegro_message(const char *format, ...)
{
  char    text[1024];
  va_list args;

  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  ClipCursor(NULL);
  MessageBox(main_window, text, "Vertigo", MB_OK | MB_ICONWARNING);
}

/* ---------- C library functions that DJGPP had ---------- */

static unsigned int random_state = 1;

void srandom(unsigned int seed)
{
  random_state = seed ? seed : 1;
}

long random(void)
{
  random_state ^= random_state << 13;
  random_state ^= random_state >> 17;
  random_state ^= random_state << 5;
  return (long)(random_state >> 1);
}
