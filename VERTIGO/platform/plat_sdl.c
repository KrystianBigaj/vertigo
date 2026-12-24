/*
    OpenGL port of the Vertigo flight simulator.
    System layer for Linux and similar systems, on top of SDL 2.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include <SDL.h>

#include "plat_internal.h"

static SDL_Window   *main_window;
static SDL_GLContext gl_context;

static int fail(const char *what)
{
  snprintf(allegro_error, sizeof(allegro_error), "%s: %s", what, SDL_GetError());
  return 0;
}

/* ---------- Startup, time ---------- */

int sys_init(void)
{
  SDL_SetHint(SDL_HINT_APP_NAME, "Vertigo");
  SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");   /* It is a normal window */
  if (SDL_Init(SDL_INIT_VIDEO) != 0) return fail("Cannot open the display");
  return 1;
}

void sys_shutdown(void)
{
  SDL_Quit();
}

void sys_program_directory(char *path, int size)
{
  char  *base = SDL_GetBasePath();
  size_t length;

  snprintf(path, size, "%s", base ? base : "");
  SDL_free(base);
  length = strlen(path);
  if (length && path[length - 1] == '/') path[length - 1] = 0;
}

void sys_message(const char *text)
{
  fprintf(stderr, "%s\n", text);
  if (main_window) SDL_SetWindowGrab(main_window, SDL_FALSE);
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Vertigo", text, main_window);
}

unsigned int sys_msec(void)
{
  return SDL_GetTicks();
}

double sys_seconds(void)
{
  return (double)SDL_GetPerformanceCounter() / SDL_GetPerformanceFrequency();
}

void sys_sleep(int msec)
{
  SDL_Delay(msec);
}

/* ---------- Cursor ---------- */

/* SDL counts window sizes and mouse positions in units that may be larger
   than a pixel, depending on the scaling of the desktop */
static float pixels_per_unit(void)
{
  int window_w, w, h;

  SDL_GetWindowSize(main_window, &window_w, NULL);
  SDL_GL_GetDrawableSize(main_window, &w, &h);
  return window_w > 0 && w > 0 ? (float)w / window_w : 1;
}

static int to_pixels(int units)
{
  return (int)(units * pixels_per_unit());
}

void sys_set_cursor(int visible, int confined)
{
  SDL_ShowCursor(visible ? SDL_ENABLE : SDL_DISABLE);
  SDL_SetWindowMouseGrab(main_window, confined ? SDL_TRUE : SDL_FALSE);
}

void sys_move_cursor(int x, int y)
{
  float scale = pixels_per_unit();

  if (SDL_GetKeyboardFocus() == main_window)
    SDL_WarpMouseInWindow(main_window, (int)(x / scale), (int)(y / scale));
}

/* ---------- Keyboard ---------- */

/* The keys that may move with the keyboard layout */
static int translate_symbol(SDL_Keycode symbol)
{
  if (symbol >= SDLK_a && symbol <= SDLK_z) return KEY_A + (symbol - SDLK_a);
  if (symbol >= SDLK_0 && symbol <= SDLK_9) return KEY_0 + (symbol - SDLK_0);
  switch (symbol) {
    case SDLK_MINUS:  return KEY_MINUS;
    case SDLK_COMMA:  return KEY_COMMA;
    case SDLK_PERIOD: return KEY_STOP;
  }
  return KEY_OTHER;
}

static int translate_key(const SDL_Keysym *keysym)
{
  SDL_Scancode scan = keysym->scancode;
  int          key;

  if (scan >= SDL_SCANCODE_F1 && scan <= SDL_SCANCODE_F12) return KEY_F1 + (scan - SDL_SCANCODE_F1);
  if (scan >= SDL_SCANCODE_KP_1 && scan <= SDL_SCANCODE_KP_9)
    return KEY_1_PAD + (scan - SDL_SCANCODE_KP_1);

  switch (scan) {
    case SDL_SCANCODE_KP_0:        return KEY_0_PAD;
    case SDL_SCANCODE_KP_PERIOD:   return KEY_DEL_PAD;
    case SDL_SCANCODE_KP_DIVIDE:   return KEY_SLASH_PAD;
    case SDL_SCANCODE_KP_MULTIPLY: return KEY_ASTERISK;
    case SDL_SCANCODE_KP_MINUS:    return KEY_MINUS_PAD;
    case SDL_SCANCODE_KP_PLUS:     return KEY_PLUS_PAD;
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_RETURN:      return KEY_ENTER;
    case SDL_SCANCODE_ESCAPE:      return KEY_ESC;
    case SDL_SCANCODE_BACKSPACE:   return KEY_BACKSPACE;
    case SDL_SCANCODE_TAB:         return KEY_TAB;
    case SDL_SCANCODE_SPACE:       return KEY_SPACE;
    case SDL_SCANCODE_INSERT:      return KEY_INSERT;
    case SDL_SCANCODE_DELETE:      return KEY_DEL;
    case SDL_SCANCODE_HOME:        return KEY_HOME;
    case SDL_SCANCODE_END:         return KEY_END;
    case SDL_SCANCODE_PAGEUP:      return KEY_PGUP;
    case SDL_SCANCODE_PAGEDOWN:    return KEY_PGDN;
    case SDL_SCANCODE_LEFT:        return KEY_LEFT;
    case SDL_SCANCODE_RIGHT:       return KEY_RIGHT;
    case SDL_SCANCODE_UP:          return KEY_UP;
    case SDL_SCANCODE_DOWN:        return KEY_DOWN;
    default:                       break;
  }

  key = translate_symbol(keysym->sym);
  if (key == KEY_OTHER && scan < SDL_SCANCODE_RETURN) {
    /* No Latin letter or digit there, as in Greek: go by the US position */
    if (scan >= SDL_SCANCODE_A && scan <= SDL_SCANCODE_Z) key = KEY_A + (scan - SDL_SCANCODE_A);
    if (scan >= SDL_SCANCODE_1 && scan <= SDL_SCANCODE_9) key = KEY_1 + (scan - SDL_SCANCODE_1);
    if (scan == SDL_SCANCODE_0)                           key = KEY_0;
  }
  return key;
}

static int is_modifier(SDL_Scancode scan)
{
  return (scan >= SDL_SCANCODE_LCTRL && scan <= SDL_SCANCODE_RGUI) || scan == SDL_SCANCODE_MODE ||
         scan == SDL_SCANCODE_CAPSLOCK || scan == SDL_SCANCODE_NUMLOCKCLEAR;
}

static void key_down(const SDL_KeyboardEvent *event)
{
  const SDL_Keysym *keysym = &event->keysym;
  int               shifts = 0;

  if (is_modifier(keysym->scancode)) return;
  if (keysym->mod & KMOD_SHIFT) shifts |= KB_SHIFT_FLAG;
  if (keysym->mod & KMOD_CTRL)  shifts |= KB_CTRL_FLAG;
  if (keysym->mod & KMOD_ALT)   shifts |= KB_ALT_FLAG;

  if ((shifts & KB_ALT_FLAG) && keysym->scancode == SDL_SCANCODE_RETURN) {
    if (!event->repeat) toggle_fullscreen();
  }
  else if ((shifts & KB_ALT_FLAG) && keysym->scancode == SDL_SCANCODE_F4) {
    if (!event->repeat) close_event();               /* For window managers that do not do this */
  }
  else key_event(translate_key(keysym), shifts);
}

/* ---------- Window ---------- */

static int mouse_button(int button)
{
  return button == SDL_BUTTON_LEFT ? 1 : button == SDL_BUTTON_RIGHT ? 2 : 0;
}

void sys_pump(void)
{
  SDL_Event e;
  int       repaint = 0;

  while (SDL_PollEvent(&e)) {
    switch (e.type) {
    case SDL_QUIT:                                   /* Also Ctrl+C in the terminal */
      close_event();
      break;
    case SDL_KEYDOWN:
      key_down(&e.key);
      break;
    case SDL_MOUSEMOTION:
      mouse_move_event(to_pixels(e.motion.x), to_pixels(e.motion.y));
      break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
      if (mouse_button(e.button.button))
        mouse_button_event(mouse_button(e.button.button), e.type == SDL_MOUSEBUTTONDOWN,
                           to_pixels(e.button.x), to_pixels(e.button.y));
      break;
    case SDL_MOUSEWHEEL:
      mouse_wheel_event(e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y);
      break;
    case SDL_WINDOWEVENT:
      switch (e.window.event) {
      case SDL_WINDOWEVENT_EXPOSED:
      case SDL_WINDOWEVENT_SIZE_CHANGED: repaint = 1;    break;
      case SDL_WINDOWEVENT_FOCUS_GAINED: focus_event(1); break;
      case SDL_WINDOWEVENT_FOCUS_LOST:   focus_event(0); break;
      }
      break;
    }
  }
  if (repaint) repaint_event();
}

void sys_window_size(int *w, int *h)
{
  *w = *h = 0;
  if (main_window) SDL_GL_GetDrawableSize(main_window, w, h);
}

void sys_set_fullscreen(int on)
{
  SDL_SetWindowFullscreen(main_window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

int sys_open_window(void)
{
  SDL_Rect work;
  int      w = 1280, h = 720;

  /* 16:9, three quarters of the height of the desktop */
  if (SDL_GetDisplayUsableBounds(0, &work) == 0 && work.w > 0 && work.h > 0) {
    h = work.h * 3 / 4;
    w = h * 16 / 9;
    if (w > work.w) w = work.w;
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);

  main_window = SDL_CreateWindow("Vertigo", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                                 SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                 SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN);
  if (!main_window) return fail("Cannot create a window");
  gl_context = SDL_GL_CreateContext(main_window);
  if (!gl_context) {
    fail("OpenGL 3.3 is not supported by the graphics driver");
    sys_close_window();
    return 0;
  }
  return 1;
}

void sys_show_window(void)
{
  SDL_ShowWindow(main_window);
  SDL_RaiseWindow(main_window);
}

void sys_close_window(void)
{
  if (gl_context) SDL_GL_DeleteContext(gl_context);
  gl_context = NULL;
  SDL_DestroyWindow(main_window);
  main_window = NULL;
}

/* ---------- OpenGL ---------- */

void *sys_gl_function(const char *name)
{
  return SDL_GL_GetProcAddress(name);
}

void sys_swap_buffers(void)
{
  SDL_GL_SwapWindow(main_window);
}

void sys_swap_interval(int interval)
{
  SDL_GL_SetSwapInterval(interval);
}

int sys_refresh_rate(void)
{
  SDL_DisplayMode mode;
  int             display = SDL_GetWindowDisplayIndex(main_window);

  return display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0 ? mode.refresh_rate : 0;
}

/* ---------- Sound device ---------- */

const char sys_sound_name[]        = "SDL";
const char sys_sound_description[] = "SDL 2, software mixer";

static SDL_AudioDeviceID audio;

static void SDLCALL fill_audio(void *unused, Uint8 *out, int bytes)
{
  (void)unused;
  mix_audio((short *)out, bytes / 4);                /* SDL holds the lock */
}

int sys_open_sound(void)
{
  SDL_AudioSpec want = {0};

  want.freq     = OUTPUT_RATE;
  want.format   = AUDIO_S16SYS;
  want.channels = 2;
  want.samples  = 1024;                              /* 23 msec */
  want.callback = fill_audio;

  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return fail("Cannot open the sound device");
  audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
  if (!audio) return fail("Cannot open the sound device");
  SDL_PauseAudioDevice(audio, 0);
  return 1;
}

void sys_close_sound(void)
{
  SDL_CloseAudioDevice(audio);
}

void sys_lock_sound(void)
{
  SDL_LockAudioDevice(audio);
}

void sys_unlock_sound(void)
{
  SDL_UnlockAudioDevice(audio);
}

/* ---------- Joystick ---------- */

static SDL_Joystick       *joystick;
static SDL_GameController *controller;               /* The same device, if SDL knows its layout */

static void open_joystick(void)
{
  int i;

  if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER) && SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return;
  SDL_JoystickUpdate();                              /* Finds new ones */
  for (i = 0; i < SDL_NumJoysticks() && !joystick; i++) {
    if (SDL_IsGameController(i)) {
      controller = SDL_GameControllerOpen(i);
      joystick   = SDL_GameControllerGetJoystick(controller);
    }
    else {
      SDL_Joystick *candidate = SDL_JoystickOpen(i);
      if (candidate && SDL_JoystickNumAxes(candidate) >= 2) joystick = candidate;
      else SDL_JoystickClose(candidate);
    }
  }
}

static void close_joystick(void)
{
  if (controller) SDL_GameControllerClose(controller);
  else            SDL_JoystickClose(joystick);
  controller = NULL;
  joystick   = NULL;
}

static float axis_value(int axis)
{
  return SDL_JoystickGetAxis(joystick, axis) / 32767.0f;
}

static float pad_axis(SDL_GameControllerAxis axis)
{
  return SDL_GameControllerGetAxis(controller, axis) / 32767.0f;
}

int sys_read_joystick(JoystickState *state)
{
  int i;

  if (!joystick) open_joystick();
  if (!joystick) return 0;
  SDL_JoystickUpdate();
  if (!SDL_JoystickGetAttached(joystick)) {
    close_joystick();
    return 0;
  }

  if (controller) {
    state->x          = pad_axis(SDL_CONTROLLER_AXIS_LEFTX);
    state->y          = pad_axis(SDL_CONTROLLER_AXIS_LEFTY);
    state->has_rudder = 1;
    state->rudder     = pad_axis(SDL_CONTROLLER_AXIS_RIGHTX);
    for (i = 0; i < 4; i++)
      state->buttons |= SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_A + i) << i;
  }
  else {
    int naxes = SDL_JoystickNumAxes(joystick);

    /* Usual order: stick, twist or pedals, throttle. Without a twist, the
       third axis is the throttle. */
    state->x            = axis_value(0);
    state->y            = axis_value(1);
    state->has_rudder   = naxes >= 4;
    state->rudder       = naxes >= 4 ? axis_value(2) : 0;
    state->has_throttle = naxes >= 3;
    state->throttle     = naxes >= 3 ? axis_value(naxes >= 4 ? 3 : 2) : 0;
    for (i = 0; i < 4 && i < SDL_JoystickNumButtons(joystick); i++)
      state->buttons |= SDL_JoystickGetButton(joystick, i) << i;
  }
  return 1;
}
