/*
    OpenGL port of the Vertigo flight simulator.
    System layer for Windows: window, input, sound device and joystick.
    Needs nothing but the Windows SDK.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define BITMAP WindowsBitmap                 /* Allegro has a type of this name too */
#include <windows.h>
#undef BITMAP
#undef TRUE
#undef FALSE
#include <mmsystem.h>
#include <windowsx.h>

#include "plat_internal.h"

#define WINDOW_CLASS "VertigoWindow"

static HWND            main_window;
static WINDOWPLACEMENT windowed_placement = { sizeof(WINDOWPLACEMENT) };
static int             cursor_visible = 1, cursor_confined;
static int             shift_state;
static HDC             gl_dc;
static HGLRC           gl_context;

static int fail(const char *reason)
{
  snprintf(allegro_error, sizeof(allegro_error), "%s", reason);
  return 0;
}

/* ---------- Startup, time ---------- */

int sys_init(void)
{
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  timeBeginPeriod(1);
  return 1;
}

void sys_shutdown(void)
{
  timeEndPeriod(1);
}

void sys_program_directory(char *path, int size)
{
  char *p, *slash;

  GetModuleFileName(NULL, path, size);
  path[size - 1] = 0;
  for (p = path; *p; p++) if (*p == '\\') *p = '/';
  slash = strrchr(path, '/');
  if (slash) *slash = 0;
}

void sys_message(const char *text)
{
  ClipCursor(NULL);
  MessageBox(main_window, text, "Vertigo", MB_OK | MB_ICONWARNING);
}

unsigned int sys_msec(void)
{
  return timeGetTime();
}

double sys_seconds(void)
{
  LARGE_INTEGER now, frequency;

  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&now);
  return (double)now.QuadPart / frequency.QuadPart;
}

void sys_sleep(int msec)
{
  Sleep(msec);
}

/* ---------- Cursor ---------- */

static int has_focus(void)
{
  return main_window && GetForegroundWindow() == main_window;
}

static void update_cursor_clip(void)
{
  if (cursor_confined && has_focus()) {
    RECT r;
    GetClientRect(main_window, &r);
    MapWindowPoints(main_window, NULL, (POINT *)&r, 2);
    ClipCursor(&r);
  }
  else ClipCursor(NULL);
}

void sys_set_cursor(int visible, int confined)
{
  cursor_visible  = visible;
  cursor_confined = confined;
  update_cursor_clip();
  PostMessage(main_window, WM_SETCURSOR, (WPARAM)main_window, HTCLIENT);
}

void sys_move_cursor(int x, int y)
{
  POINT p = { x, y };

  if (!has_focus()) return;
  ClientToScreen(main_window, &p);
  SetCursorPos(p.x, p.y);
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

static int shift_flag(WPARAM vk)
{
  switch (vk) {
    case VK_SHIFT:   return KB_SHIFT_FLAG;
    case VK_CONTROL: return KB_CTRL_FLAG;
    case VK_MENU:    return KB_ALT_FLAG;
  }
  return 0;
}

/* ---------- Window ---------- */

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
  int x = GET_X_LPARAM(lparam), y = GET_Y_LPARAM(lparam);

  switch (message) {

  case WM_CLOSE:
    close_event();
    return 0;

  case WM_ERASEBKGND:
    return 1;

  case WM_PAINT:
    ValidateRect(window, NULL);
    repaint_event();
    return 0;

  case WM_SYSKEYDOWN:
    if (wparam == VK_F4 && (shift_state & KB_ALT_FLAG)) break;    /* Alt+F4 closes the window */
    if (wparam == VK_RETURN) {
      if (!(lparam & 0x40000000)) toggle_fullscreen();
      return 0;
    }
    /* Fall through: F10, or a key together with Alt */
  case WM_KEYDOWN:
    if (shift_flag(wparam)) shift_state |= shift_flag(wparam);
    else                    key_event(translate_key(wparam, lparam), shift_state);
    return 0;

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
    mouse_move_event(x, y);
    return 0;

  case WM_LBUTTONDOWN:
  case WM_LBUTTONDBLCLK:
  case WM_RBUTTONDOWN:
  case WM_RBUTTONDBLCLK:
    SetCapture(window);
    mouse_button_event(message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK ? 1 : 2, 1, x, y);
    return 0;

  case WM_LBUTTONUP:
  case WM_RBUTTONUP:
    if (!(wparam & (MK_LBUTTON | MK_RBUTTON))) ReleaseCapture();
    mouse_button_event(message == WM_LBUTTONUP ? 1 : 2, 0, x, y);
    return 0;

  case WM_MOUSEWHEEL:
    mouse_wheel_event(GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA);
    return 0;

  case WM_SETCURSOR:
    if (LOWORD(lparam) == HTCLIENT) {
      SetCursor(cursor_visible ? LoadCursor(NULL, IDC_ARROW) : NULL);
      return 1;
    }
    break;

  case WM_SIZE:
  case WM_MOVE:
    update_cursor_clip();
    break;

  case WM_SETFOCUS:
    update_cursor_clip();
    focus_event(1);
    break;

  case WM_KILLFOCUS:
    shift_state = 0;
    ClipCursor(NULL);
    focus_event(0);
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

void sys_pump(void)
{
  MSG msg;

  while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }
}

void sys_window_size(int *w, int *h)
{
  RECT r = {0};
  if (main_window) GetClientRect(main_window, &r);
  *w = r.right;
  *h = r.bottom;
}

void sys_set_fullscreen(int on)
{
  DWORD style = GetWindowLong(main_window, GWL_STYLE);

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

/* ---------- OpenGL context ---------- */

#define WGL_CONTEXT_MAJOR_VERSION_ARB    0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB    0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB     0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x0001

typedef HGLRC (WINAPI *create_context_type)(HDC dc, HGLRC share, const int *attributes);
typedef BOOL  (WINAPI *swap_interval_type)(int interval);

static int create_gl_context(void)
{
  static const int attributes[] = {
    WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
    WGL_CONTEXT_MINOR_VERSION_ARB, 3,
    WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
    0
  };
  PIXELFORMATDESCRIPTOR pfd = {0};
  HGLRC                 basic;
  create_context_type   create_context;
  int                   format;

  gl_dc          = GetDC(main_window);
  pfd.nSize      = sizeof(pfd);
  pfd.nVersion   = 1;
  pfd.dwFlags    = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
  pfd.iPixelType = PFD_TYPE_RGBA;
  pfd.cColorBits = 32;
  format = ChoosePixelFormat(gl_dc, &pfd);
  if (!format || !SetPixelFormat(gl_dc, format, &pfd))
    return fail("No suitable OpenGL pixel format.");

  /* A plain context is needed to ask for a modern one */
  basic = wglCreateContext(gl_dc);
  if (!basic || !wglMakeCurrent(gl_dc, basic))
    return fail("Cannot create an OpenGL context.");
  create_context = (create_context_type)wglGetProcAddress("wglCreateContextAttribsARB");
  gl_context     = create_context ? create_context(gl_dc, NULL, attributes) : NULL;
  wglMakeCurrent(NULL, NULL);
  wglDeleteContext(basic);
  if (!gl_context || !wglMakeCurrent(gl_dc, gl_context))
    return fail("OpenGL 3.3 is not supported by the graphics driver.");
  return 1;
}

void *sys_gl_function(const char *name)
{
  void *function = (void *)wglGetProcAddress(name);

  /* wglGetProcAddress does not know the functions of OpenGL 1.1 */
  return function ? function : (void *)GetProcAddress(GetModuleHandle("opengl32.dll"), name);
}

void sys_swap_buffers(void)
{
  SwapBuffers(gl_dc);
}

void sys_swap_interval(int interval)
{
  swap_interval_type swap_interval = (swap_interval_type)wglGetProcAddress("wglSwapIntervalEXT");
  if (swap_interval) swap_interval(interval);
}

int sys_refresh_rate(void)
{
  static HMONITOR last_monitor;
  static int      refresh;
  HMONITOR        monitor = MonitorFromWindow(main_window, MONITOR_DEFAULTTONEAREST);
  MONITORINFOEX   info = { .cbSize = sizeof(info) };
  DEVMODE         mode = { .dmSize = sizeof(mode) };

  if (monitor == last_monitor) return refresh;
  last_monitor = monitor;
  refresh      = 0;
  if (GetMonitorInfo(monitor, (MONITORINFO *)&info) &&
      EnumDisplaySettings(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
    refresh = (int)mode.dmDisplayFrequency;
  return refresh;
}

int sys_open_window(void)
{
  WNDCLASS    wc = {0};
  RECT        work, r;
  int         w, h;
  const DWORD style = WS_OVERLAPPEDWINDOW;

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
  if (!main_window) return fail("Cannot create a window.");
  if (!create_gl_context()) {
    sys_close_window();
    return 0;
  }
  return 1;
}

void sys_show_window(void)
{
  ShowWindow(main_window, SW_SHOWDEFAULT);
  SetForegroundWindow(main_window);
}

void sys_close_window(void)
{
  ClipCursor(NULL);
  if (gl_context) {
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(gl_context);
    gl_context = NULL;
  }
  if (gl_dc) ReleaseDC(main_window, gl_dc);
  gl_dc = NULL;
  DestroyWindow(main_window);
  main_window = NULL;
}

/* ---------- Sound device ---------- */

#define BUFFER_FRAMES 512                  /* 12 msec */
#define NBUFFERS      6

const char sys_sound_name[]        = "waveOut";
const char sys_sound_description[] = "Windows, software mixer";

static HWAVEOUT         wave_out;
static HANDLE           mixer_thread, buffer_event;
static CRITICAL_SECTION sound_lock;
static WAVEHDR          headers[NBUFFERS];
static short            buffers[NBUFFERS][BUFFER_FRAMES * 2];
static volatile LONG    stopping;

static DWORD WINAPI mixer_main(LPVOID unused)
{
  int i;

  (void)unused;
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  while (!stopping) {
    for (i = 0; i < NBUFFERS; i++) {
      if (headers[i].dwFlags & WHDR_DONE) {
        headers[i].dwFlags &= ~WHDR_DONE;
        sys_lock_sound();
        mix_audio((short *)headers[i].lpData, BUFFER_FRAMES);
        sys_unlock_sound();
        waveOutWrite(wave_out, headers + i, sizeof(WAVEHDR));
      }
    }
    WaitForSingleObject(buffer_event, 100);
  }
  return 0;
}

int sys_open_sound(void)
{
  WAVEFORMATEX format = {0};
  int          i;

  format.wFormatTag      = WAVE_FORMAT_PCM;
  format.nChannels       = 2;
  format.nSamplesPerSec  = OUTPUT_RATE;
  format.wBitsPerSample  = 16;
  format.nBlockAlign     = 4;
  format.nAvgBytesPerSec = OUTPUT_RATE * 4;

  buffer_event = CreateEvent(NULL, 0, 0, NULL);
  if (waveOutOpen(&wave_out, WAVE_MAPPER, &format, (DWORD_PTR)buffer_event, 0,
                  CALLBACK_EVENT) != MMSYSERR_NOERROR) {
    CloseHandle(buffer_event);
    return fail("Cannot open the sound device.");
  }

  InitializeCriticalSection(&sound_lock);
  for (i = 0; i < NBUFFERS; i++) {
    headers[i].lpData         = (LPSTR)buffers[i];
    headers[i].dwBufferLength = sizeof(buffers[i]);
    waveOutPrepareHeader(wave_out, headers + i, sizeof(WAVEHDR));
    headers[i].dwFlags |= WHDR_DONE;                 /* Ready to be filled */
  }
  stopping     = 0;
  mixer_thread = CreateThread(NULL, 0, mixer_main, NULL, 0, NULL);
  return 1;
}

void sys_close_sound(void)
{
  int i;

  InterlockedExchange(&stopping, 1);
  SetEvent(buffer_event);
  WaitForSingleObject(mixer_thread, INFINITE);
  CloseHandle(mixer_thread);
  waveOutReset(wave_out);
  for (i = 0; i < NBUFFERS; i++) waveOutUnprepareHeader(wave_out, headers + i, sizeof(WAVEHDR));
  waveOutClose(wave_out);
  CloseHandle(buffer_event);
  DeleteCriticalSection(&sound_lock);
}

void sys_lock_sound(void)
{
  EnterCriticalSection(&sound_lock);
}

void sys_unlock_sound(void)
{
  LeaveCriticalSection(&sound_lock);
}

/* ---------- Joystick ---------- */

static float axis_value(DWORD value, UINT low, UINT high)
{
  return high > low ? 2.0f * ((float)value - low) / (high - low) - 1 : 0;
}

int sys_read_joystick(JoystickState *state)
{
  static JOYCAPS caps;
  static int     device = -1;
  JOYINFOEX      info = { .dwSize = sizeof(info), .dwFlags = JOY_RETURNALL };
  int            i, n = device < 0 ? (int)joyGetNumDevs() : 0;

  for (i = 0; i < n && device < 0; i++)
    if (joyGetPosEx(i, &info) == JOYERR_NOERROR &&
        joyGetDevCaps(i, &caps, sizeof(caps)) == JOYERR_NOERROR) device = i;
  if (device < 0) return 0;

  if (joyGetPosEx(device, &info) != JOYERR_NOERROR) {
    device = -1;                                     /* Unplugged */
    return 0;
  }
  state->x            = axis_value(info.dwXpos, caps.wXmin, caps.wXmax);
  state->y            = axis_value(info.dwYpos, caps.wYmin, caps.wYmax);
  state->has_rudder   = (caps.wCaps & JOYCAPS_HASR) != 0;
  state->rudder       = axis_value(info.dwRpos, caps.wRmin, caps.wRmax);
  state->has_throttle = (caps.wCaps & JOYCAPS_HASZ) != 0;
  state->throttle     = axis_value(info.dwZpos, caps.wZmin, caps.wZmax);
  state->buttons      = (int)info.dwButtons;
  return 1;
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
