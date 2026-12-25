/*
    OpenGL port of the Vertigo flight simulator.
    System layer for Android: window, touch screen, game pad, sensors, sound
    device, and the data files inside of the app package.

    The activity is android/java/vertigo/flightsim/VertigoActivity.java. It is a
    NativeActivity, and the "glue" of the NDK gives the game a thread of its own.
    So the game can keep its loops, as long as it calls sys_pump() in them.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"
#include "touch.h"

/* djgpp_compat.h replaces these for the game */
#undef fopen
#undef exit
#undef main

#include <EGL/egl.h>
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/sensor.h>
#include <android/window.h>
#include <jni.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <unistd.h>

#ifndef NDEBUG
#  define NDEBUG                             /* The glue would log each movement of a finger */
#endif

/* A new thread gets a stack of 1 MB here. The game has 8 MB on the other systems. */
#define GAME_STACK (8 * 1024 * 1024)
#define pthread_attr_init(attr) (pthread_attr_init(attr), pthread_attr_setstacksize(attr, GAME_STACK))
#include <android_native_app_glue.c>
#undef pthread_attr_init

#define log_error(...) __android_log_print(ANDROID_LOG_ERROR, "Vertigo", __VA_ARGS__)

static struct android_app *app;
static JNIEnv             *java;             /* For the thread of the game */
static int                 resumed, has_window_focus;
static int                 focused;          /* Both: this is what the player is looking at */

static int fail(const char *reason)
{
  snprintf(allegro_error, sizeof(allegro_error), "%s", reason);
  return 0;
}

/* ---------- Calls to and from the activity ---------- */

/* The activity reports these from its own thread */
static atomic_int  inset_left, inset_top, inset_right, inset_bottom;
static atomic_int  display_rotation, display_refresh, backs_pressed;
static ALooper    *_Atomic game_looper;

JNIEXPORT void JNICALL
Java_vertigo_flightsim_VertigoActivity_displayChanged(JNIEnv *env, jclass class, jint left, jint top,
                                                      jint right, jint bottom, jint rotation, jfloat refresh)
{
  (void)env;
  (void)class;
  inset_left       = left;
  inset_top        = top;
  inset_right      = right;
  inset_bottom     = bottom;
  display_rotation = rotation;
  display_refresh  = (int)(refresh + 0.5f);
}

JNIEXPORT void JNICALL
Java_vertigo_flightsim_VertigoActivity_backPressed(JNIEnv *env, jclass class)
{
  ALooper *looper = game_looper;

  (void)env;
  (void)class;
  backs_pressed++;
  if (looper) ALooper_wake(looper);
}

/* Calls a method of the activity that takes a text, or nothing if text is NULL */
static void call_activity(const char *method, const char *text)
{
  jobject   activity = app->activity->clazz;                 /* The object, in spite of its name */
  jclass    class    = (*java)->GetObjectClass(java, activity);
  jmethodID id       = (*java)->GetMethodID(java, class, method, text ? "(Ljava/lang/String;)V" : "()V");

  if (id && text) {
    jstring string = (*java)->NewStringUTF(java, text);
    if (string) (*java)->CallVoidMethod(java, activity, id, string);
    (*java)->DeleteLocalRef(java, string);
  }
  else if (id) (*java)->CallVoidMethod(java, activity, id);
  if ((*java)->ExceptionCheck(java)) {
    (*java)->ExceptionDescribe(java);
    (*java)->ExceptionClear(java);
  }
  (*java)->DeleteLocalRef(java, class);
}

/* ---------- Data files ---------- */

static int read_asset(void *asset, char *buffer, int size)
{
  return AAsset_read(asset, buffer, size);
}

static fpos_t seek_asset(void *asset, fpos_t offset, int whence)
{
  return AAsset_seek(asset, offset, whence);
}

static int close_asset(void *asset)
{
  AAsset_close(asset);
  return 0;
}

/* What the game has written itself is in the current directory. Everything else
   is read from the package, without copying it to the phone first. */
FILE *android_fopen(const char *name, const char *mode)
{
  FILE   *fp = fopen(name, mode);
  AAsset *asset;

  if (fp || mode[0] != 'r' || !app) return fp;
  asset = AAssetManager_open(app->activity->assetManager, name, AASSET_MODE_RANDOM);
  if (!asset) return NULL;
  fp = funopen(asset, read_asset, NULL, seek_asset, close_asset);
  if (!fp) AAsset_close(asset);
  return fp;
}

void sys_program_directory(char *path, int size)
{
  if (size > 0) path[0] = 0;                                 /* There are no files next to it */
}

/* ---------- Window ---------- */

static EGLDisplay display = EGL_NO_DISPLAY;
static EGLConfig  config;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface surface = EGL_NO_SURFACE;
static int        surface_w, surface_h;                      /* 0 while there is none */

static int fail_egl(const char *what)
{
  snprintf(allegro_error, sizeof(allegro_error), "%s (EGL error 0x%x)", what, eglGetError());
  log_error("%s", allegro_error);
  return 0;
}

static void measure_surface(void)
{
  surface_w = surface_h = 0;
  if (surface == EGL_NO_SURFACE) return;
  eglQuerySurface(display, surface, EGL_WIDTH, &surface_w);
  eglQuerySurface(display, surface, EGL_HEIGHT, &surface_h);
}

static void close_surface(void)
{
  if (surface == EGL_NO_SURFACE) return;
  eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(display, surface);
  surface = EGL_NO_SURFACE;
  measure_surface();
}

/* Android takes the window away whenever the player goes to another app. The
   context, with everything in it, stays. */
static int open_surface(void)
{
  EGLint format;

  close_surface();
  if (!app->window) return 0;
  eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &format);
  ANativeWindow_setBuffersGeometry(app->window, 0, 0, format);
  surface = eglCreateWindowSurface(display, config, app->window, NULL);
  if (surface == EGL_NO_SURFACE) return fail_egl("Cannot draw in the window");
  if (!eglMakeCurrent(display, surface, surface, context)) {
    fail_egl("Cannot use OpenGL ES in the window");
    close_surface();
    return 0;
  }
  measure_surface();
  return 1;
}

static int get_attribute(EGLConfig c, EGLint attribute)
{
  EGLint value = 0;
  eglGetConfigAttrib(display, c, attribute, &value);
  return value;
}

/* eglChooseConfig() prefers more than 8 bits for a color if there are any, so
   look for what is wanted in all that it finds */
static int choose_config(int samples)
{
  const EGLint attributes[] = {
    EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_SAMPLES, samples, EGL_NONE
  };
  EGLConfig found[128];
  EGLint    i, n = 0;

  if (!eglChooseConfig(display, attributes, found, 128, &n)) return 0;
  for (i = 0; i < n; i++) {
    if (get_attribute(found[i], EGL_RED_SIZE) == 8 && get_attribute(found[i], EGL_GREEN_SIZE) == 8 &&
        get_attribute(found[i], EGL_BLUE_SIZE) == 8 && get_attribute(found[i], EGL_SAMPLES) == samples) {
      config = found[i];
      return 1;
    }
  }
  return 0;
}

static int create_context(void)
{
  const EGLint attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};

  context = eglCreateContext(display, config, EGL_NO_CONTEXT, attributes);
  return context != EGL_NO_CONTEXT;
}

int sys_open_window(void)
{
  sys_pump();                                                /* Waits for the window */
  display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(display, NULL, NULL)) return fail_egl("Cannot open the display");
  if (!choose_config(4) && !choose_config(2) && !choose_config(0))
    return fail("The graphics processor does not support OpenGL ES 3.0.");
  if (!create_context()) return fail_egl("Cannot start OpenGL ES 3.0");
  if (open_surface()) return 1;
  sys_close_window();
  return 0;
}

void sys_show_window(void)
{
}

void sys_close_window(void)
{
  close_surface();
  if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
  if (display != EGL_NO_DISPLAY) eglTerminate(display);
  context = EGL_NO_CONTEXT;
  display = EGL_NO_DISPLAY;
}

void sys_window_size(int *w, int *h)
{
  *w = surface_w;
  *h = surface_h;
}

void sys_set_fullscreen(int on)
{
  (void)on;                                                  /* It always is */
}

float sys_pixels_per_dp(void)
{
  int density = AConfiguration_getDensity(app->config);

  if (density < ACONFIGURATION_DENSITY_LOW || density >= ACONFIGURATION_DENSITY_ANY)
    density = ACONFIGURATION_DENSITY_MEDIUM;                 /* Unknown */
  return density / 160.0f;
}

void sys_safe_area(int *left, int *top, int *right, int *bottom)
{
  *left   = inset_left;
  *top    = inset_top;
  *right  = inset_right;
  *bottom = inset_bottom;
}

void sys_leave_to_background(void)
{
  call_activity("leaveToBackground", NULL);
}

/* ---------- OpenGL ES ---------- */

void *sys_gl_function(const char *name)
{
  return (void *)eglGetProcAddress(name);
}

void sys_swap_buffers(void)
{
  if (surface == EGL_NO_SURFACE) return;
  if (!eglSwapBuffers(display, surface) && eglGetError() == EGL_CONTEXT_LOST) {
    /* The graphics driver was restarted. Nothing is lost that gl_init() does not make. */
    close_surface();
    eglDestroyContext(display, context);
    if (!create_context() || !open_surface() || !gl_init()) log_error("%s", allegro_error);
    return;
  }
  measure_surface();                                         /* It follows the window */
}

void sys_swap_interval(int interval)
{
  eglSwapInterval(display, interval);
}

int sys_refresh_rate(void)
{
  return display_refresh;
}

/* ---------- Mouse pointer ---------- */

/* This is called with 0 when a flight begins, and with 1 when it stops. Someone
   who flies by tilting the phone may not touch the screen for minutes. */
void sys_set_cursor(int visible, int confined)
{
  (void)confined;
  if (visible) ANativeActivity_setWindowFlags(app->activity, 0, AWINDOW_FLAG_KEEP_SCREEN_ON);
  else         ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_KEEP_SCREEN_ON, 0);
}

void sys_move_cursor(int x, int y)
{
  (void)x;
  (void)y;
}

/* ---------- Touch screen and mouse ---------- */

static int handle_pointer(const AInputEvent *event)
{
  int32_t action = AMotionEvent_getAction(event);
  size_t  index  = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
  size_t  i, n   = AMotionEvent_getPointerCount(event);

  if (index >= n) return 0;
#define SEND(i, phase) finger_event(AMotionEvent_getPointerId(event, i), phase, \
                                    (int)AMotionEvent_getX(event, i), (int)AMotionEvent_getY(event, i))
  switch (action & AMOTION_EVENT_ACTION_MASK) {
  case AMOTION_EVENT_ACTION_DOWN:
  case AMOTION_EVENT_ACTION_POINTER_DOWN:
    SEND(index, FINGER_DOWN);
    return 1;
  case AMOTION_EVENT_ACTION_UP:
  case AMOTION_EVENT_ACTION_POINTER_UP:
    SEND(index, FINGER_UP);
    return 1;
  case AMOTION_EVENT_ACTION_MOVE:
    for (i = 0; i < n; i++) SEND(i, FINGER_MOVE);
    return 1;
  case AMOTION_EVENT_ACTION_CANCEL:                          /* The system needs the fingers itself */
    for (i = 0; i < n; i++) SEND(i, FINGER_UP);
    return 1;
  case AMOTION_EVENT_ACTION_SCROLL:
    mouse_move_event((int)AMotionEvent_getX(event, 0), (int)AMotionEvent_getY(event, 0));
    mouse_wheel_event((int)AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_VSCROLL, 0));
    return 1;
  }
#undef SEND
  return 0;
}

/* ---------- Game pad ---------- */

static struct { float x, y, rudder, throttle; int buttons; } pad;

static float larger(float a, float b)
{
  return a > b ? a : b;
}

/* The cross is a pair of axes too: views while flying, and the way through the menus */
static void handle_cross(float value, int *last, int low_key, int high_key)
{
  int now = value < -0.5f ? -1 : value > 0.5f ? 1 : 0;

  if (now != *last && now) key_event(now < 0 ? low_key : high_key, 0);
  *last = now;
}

static int handle_pad(const AInputEvent *event)
{
  static int cross_x, cross_y;

#define AXIS(axis) AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_##axis, 0)
  handle_cross(AXIS(HAT_X), &cross_x, KEY_LEFT, KEY_RIGHT);
  handle_cross(AXIS(HAT_Y), &cross_y, KEY_UP, KEY_DOWN);
  pad.x        = AXIS(X);
  pad.y        = AXIS(Y);
  pad.rudder   = AXIS(Z);                                    /* The right stick */
  pad.throttle = larger(AXIS(RTRIGGER), AXIS(GAS)) - larger(AXIS(LTRIGGER), AXIS(BRAKE));
#undef AXIS
  return 1;
}

/* Returns 0 if it is not a button of a game pad */
static int handle_pad_button(int code, int down)
{
  static const struct { int code, key, menu_key, shifts; } keys[] = {
    {AKEYCODE_BUTTON_A,      0,           KEY_ENTER},        /* See below */
    {AKEYCODE_BUTTON_B,      0,           KEY_ESC},
    {AKEYCODE_BUTTON_X,      KEY_G,       0},
    {AKEYCODE_BUTTON_Y,      0,           0},
    {AKEYCODE_BUTTON_L1,     KEY_UP,      0, KB_SHIFT_FLAG},
    {AKEYCODE_BUTTON_R1,     KEY_DOWN,    0, KB_SHIFT_FLAG},
    {AKEYCODE_BUTTON_THUMBL, KEY_B,       0},
    {AKEYCODE_BUTTON_THUMBR, KEY_5_PAD,   0},
    {AKEYCODE_BUTTON_START,  KEY_ESC,     KEY_ESC},
    {AKEYCODE_BUTTON_SELECT, KEY_P,       0},
  };
  int i;

  for (i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); i++) {
    if (keys[i].code != code) continue;
    if (code == AKEYCODE_BUTTON_A) pad.buttons = (pad.buttons & ~1) | (down ? 1 : 0);      /* Guns */
    if (code == AKEYCODE_BUTTON_B) pad.buttons = (pad.buttons & ~2) | (down ? 2 : 0);      /* Brakes */
    if (down && is_flying()) {
      if (code == AKEYCODE_BUTTON_Y) touch_next_view();
      if (keys[i].key) key_event(keys[i].key, keys[i].shifts);
    }
    else if (down && keys[i].menu_key) key_event(keys[i].menu_key, 0);
    return 1;
  }
  return 0;
}

int sys_read_joystick(JoystickState *state)
{
  static double last;
  double        now = sys_seconds();
  float         step = (float)(now - last);

  last = now;
  if (step > 0.1f) step = 0;
  touch_move_throttle(pad.throttle * step * 0.7f);           /* From one end to the other in 1.4 sec */

  touch_read_joystick(state);
  state->x       += pad.x;                                   /* Whichever is in use: the other is 0 */
  state->y       += pad.y;
  state->rudder  += pad.rudder;
  state->buttons |= pad.buttons;
  return 1;
}

/* ---------- Keyboard ---------- */

static int translate_key(int code)
{
  if (code >= AKEYCODE_A && code <= AKEYCODE_Z)                 return KEY_A + (code - AKEYCODE_A);
  if (code >= AKEYCODE_0 && code <= AKEYCODE_9)                 return KEY_0 + (code - AKEYCODE_0);
  if (code >= AKEYCODE_NUMPAD_0 && code <= AKEYCODE_NUMPAD_9)   return KEY_0_PAD + (code - AKEYCODE_NUMPAD_0);
  if (code >= AKEYCODE_F1 && code <= AKEYCODE_F12)              return KEY_F1 + (code - AKEYCODE_F1);
  switch (code) {
    case AKEYCODE_NUMPAD_DOT:      return KEY_DEL_PAD;
    case AKEYCODE_NUMPAD_DIVIDE:   return KEY_SLASH_PAD;
    case AKEYCODE_NUMPAD_MULTIPLY: return KEY_ASTERISK;
    case AKEYCODE_NUMPAD_SUBTRACT: return KEY_MINUS_PAD;
    case AKEYCODE_NUMPAD_ADD:      return KEY_PLUS_PAD;
    case AKEYCODE_NUMPAD_ENTER:
    case AKEYCODE_DPAD_CENTER:
    case AKEYCODE_ENTER:           return KEY_ENTER;
    case AKEYCODE_ESCAPE:          return KEY_ESC;
    case AKEYCODE_DEL:             return KEY_BACKSPACE;     /* That is its name */
    case AKEYCODE_FORWARD_DEL:     return KEY_DEL;
    case AKEYCODE_TAB:             return KEY_TAB;
    case AKEYCODE_SPACE:           return KEY_SPACE;
    case AKEYCODE_MINUS:           return KEY_MINUS;
    case AKEYCODE_COMMA:           return KEY_COMMA;
    case AKEYCODE_PERIOD:          return KEY_STOP;
    case AKEYCODE_INSERT:          return KEY_INSERT;
    case AKEYCODE_MOVE_HOME:       return KEY_HOME;
    case AKEYCODE_MOVE_END:        return KEY_END;
    case AKEYCODE_PAGE_UP:         return KEY_PGUP;
    case AKEYCODE_PAGE_DOWN:       return KEY_PGDN;
    case AKEYCODE_DPAD_LEFT:       return KEY_LEFT;
    case AKEYCODE_DPAD_RIGHT:      return KEY_RIGHT;
    case AKEYCODE_DPAD_UP:         return KEY_UP;
    case AKEYCODE_DPAD_DOWN:       return KEY_DOWN;
  }
  return 0;                                                  /* Volume keys and others for the system */
}

static int handle_key(const AInputEvent *event)
{
  int code   = AKeyEvent_getKeyCode(event);
  int down   = AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN;
  int meta   = AKeyEvent_getMetaState(event);
  int shifts = 0, key;

  if (handle_pad_button(code, down)) return 1;
  if (code == AKEYCODE_BACK) {
    /* Since Android 13, the activity reports it, and the key comes here in addition */
    if (!down && AConfiguration_getSdkVersion(app->config) < 33) back_event();
    return 1;
  }
  key = translate_key(code);
  if (!key) return 0;
  if (meta & AMETA_SHIFT_ON) shifts |= KB_SHIFT_FLAG;
  if (meta & AMETA_CTRL_ON)  shifts |= KB_CTRL_FLAG;
  if (meta & AMETA_ALT_ON)   shifts |= KB_ALT_FLAG;
  if (down) key_event(key, shifts);
  return 1;
}

static int32_t handle_input(struct android_app *unused, AInputEvent *event)
{
  int32_t source = AInputEvent_getSource(event);

  (void)unused;
  if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY)              return handle_key(event);
  if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK)      return handle_pad(event);
  if (source & AINPUT_SOURCE_CLASS_POINTER)                             return handle_pointer(event);
  return 0;
}

/* ---------- Tilt ---------- */

#define TILT_PERIOD 16000                                    /* Microseconds */

static struct android_poll_source tilt_source;
static ASensorEventQueue         *tilt_queue;
static const ASensor             *tilt_sensor;
static int                        tilt_wanted, tilt_running, tilt_known;
static float                      tilt[3];                   /* Along the axes of the device */

static void read_sensor(struct android_app *unused1, struct android_poll_source *unused2)
{
  ASensorEvent event;
  int          i;

  (void)unused1;
  (void)unused2;
  while (ASensorEventQueue_getEvents(tilt_queue, &event, 1) > 0) {
    /* The accelerometer also feels each movement of the hand */
    float part = !tilt_known ? 1 : event.type == ASENSOR_TYPE_GRAVITY ? 0.5f : 0.15f;
    for (i = 0; i < 3; i++) tilt[i] += (event.data[i] - tilt[i]) * part;
    tilt_known = 1;
  }
}

static void update_sensor(void)
{
  int run = tilt_wanted && focused;

  if (run && !tilt_queue) {
    ASensorManager *manager = ASensorManager_getInstanceForPackage("vertigo.flightsim");

    tilt_sensor = ASensorManager_getDefaultSensor(manager, ASENSOR_TYPE_GRAVITY);
    if (!tilt_sensor) tilt_sensor = ASensorManager_getDefaultSensor(manager, ASENSOR_TYPE_ACCELEROMETER);
    if (!tilt_sensor) return;
    tilt_source.id      = LOOPER_ID_USER;
    tilt_source.app     = app;
    tilt_source.process = read_sensor;
    tilt_queue = ASensorManager_createEventQueue(manager, app->looper, LOOPER_ID_USER, NULL, &tilt_source);
  }
  if (!tilt_queue || run == tilt_running) return;
  tilt_running = run;
  tilt_known   = 0;
  if (run) {
    ASensorEventQueue_enableSensor(tilt_queue, tilt_sensor);
    ASensorEventQueue_setEventRate(tilt_queue, tilt_sensor, TILT_PERIOD);
  }
  else ASensorEventQueue_disableSensor(tilt_queue, tilt_sensor);
}

void sys_enable_tilt(int on)
{
  tilt_wanted = on;
  update_sensor();
}

int sys_read_tilt(float up[3])
{
  /* The axes stay with the device when the picture on it turns */
  switch (display_rotation) {
  case 1:  up[0] = -tilt[1]; up[1] =  tilt[0]; break;
  case 2:  up[0] = -tilt[0]; up[1] = -tilt[1]; break;
  case 3:  up[0] =  tilt[1]; up[1] = -tilt[0]; break;
  default: up[0] =  tilt[0]; up[1] =  tilt[1]; break;
  }
  up[2] = tilt[2];
  return tilt_known;
}

/* ---------- Sound device ---------- */

const char sys_sound_name[]        = "AAudio";
const char sys_sound_description[] = "AAudio, software mixer";

static AAudioStream   *stream;
static pthread_mutex_t sound_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int      sound_lost;
static int             sound_open;

static aaudio_data_callback_result_t fill_audio(AAudioStream *unused1, void *unused2, void *out, int32_t frames)
{
  (void)unused1;
  (void)unused2;
  pthread_mutex_lock(&sound_lock);
  mix_audio(out, frames);
  pthread_mutex_unlock(&sound_lock);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

/* The stream ends when headphones are plugged in or pulled out. It cannot be
   closed from here, as this runs in its own thread. */
static void audio_failed(AAudioStream *unused1, void *unused2, aaudio_result_t error)
{
  (void)unused1;
  (void)unused2;
  (void)error;
  sound_lost = 1;
}

static int open_stream(void)
{
  AAudioStreamBuilder *builder;
  aaudio_result_t      result = AAudio_createStreamBuilder(&builder);

  if (result != AAUDIO_OK) return 0;
  AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setChannelCount(builder, 2);
  AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setDataCallback(builder, fill_audio, NULL);
  AAudioStreamBuilder_setErrorCallback(builder, audio_failed, NULL);
  /* The first time, this uses the rate of the device, which has the shortest delay */
  if (sound_open) AAudioStreamBuilder_setSampleRate(builder, output_rate);
  result = AAudioStreamBuilder_openStream(builder, &stream);
  AAudioStreamBuilder_delete(builder);
  if (result != AAUDIO_OK) {
    stream = NULL;
    return 0;
  }
  if (!sound_open) output_rate = AAudioStream_getSampleRate(stream);
  sound_lost = 0;
  if (focused) AAudioStream_requestStart(stream);
  return 1;
}

static void update_sound(void)
{
  if (!sound_open || !sound_lost) return;
  sound_lost = 0;                                            /* Without a new device, wait for the next one */
  if (stream) AAudioStream_close(stream);
  stream = NULL;
  open_stream();
}

int sys_open_sound(void)
{
  if (!open_stream()) return fail("Cannot open the sound device.");
  sound_open = 1;
  return 1;
}

void sys_close_sound(void)
{
  if (stream) AAudioStream_close(stream);
  stream     = NULL;
  sound_open = 0;
}

void sys_lock_sound(void)
{
  pthread_mutex_lock(&sound_lock);
}

void sys_unlock_sound(void)
{
  pthread_mutex_unlock(&sound_lock);
}

/* ---------- Events ---------- */

/* The two parts come in any order, but the game is only told when the whole
   changes. Twice in a row would first pause it, and then go on with it. */
static void update_focus(void)
{
  int now = resumed && has_window_focus;

  if (now == focused) return;
  focused = now;
  if (!focused) memset(&pad, 0, sizeof(pad));
  /* Newer versions of Android mute an app that begins to play before it is visible */
  if (stream && focused)  AAudioStream_requestStart(stream);
  if (stream && !focused) AAudioStream_requestPause(stream);
  update_sensor();
  focus_event(focused);
}

static void handle_command(struct android_app *unused, int32_t command)
{
  (void)unused;
  switch (command) {
  case APP_CMD_INIT_WINDOW:
    if (context != EGL_NO_CONTEXT) open_surface();
    break;
  case APP_CMD_TERM_WINDOW:
    close_surface();
    break;
  case APP_CMD_GAINED_FOCUS: has_window_focus = 1; update_focus(); break;
  case APP_CMD_LOST_FOCUS:   has_window_focus = 0; update_focus(); break;
  case APP_CMD_RESUME:       resumed = 1;          update_focus(); break;
  case APP_CMD_PAUSE:        resumed = 0;          update_focus(); break;
  }
}

/* Handles one event, waiting for it up to msec. -1: as long as it takes. */
static int pump_event(int msec)
{
  struct android_poll_source *source = NULL;
  int                         id = ALooper_pollOnce(msec, NULL, NULL, (void **)&source);

  if (id >= 0 && source) source->process(app, source);
  return id != ALOOPER_POLL_TIMEOUT && id != ALOOPER_POLL_ERROR;
}

/* While the game is not on the screen, this does not return. Everything stands
   still then, and uses no power. */
void sys_pump(void)
{
  int visible;

  do {
    visible = resumed && app->window;
    while (pump_event(visible ? 0 : -1)) {
      visible = resumed && app->window;
      if (app->destroyRequested) _exit(0);                   /* The player has closed it */
    }
  } while (!visible);

  while (backs_pressed > 0) {
    backs_pressed--;
    back_event();
  }
  update_sound();
}

/* ---------- Startup, time ---------- */

int sys_init(void)
{
  return 1;
}

void sys_shutdown(void)
{
}

void sys_message(const char *text)
{
  log_error("%s", text);
  call_activity("showMessage", text);
}

unsigned int sys_msec(void)
{
  struct timespec now;

  clock_gettime(CLOCK_MONOTONIC, &now);
  return (unsigned int)((unsigned long long)now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

double sys_seconds(void)
{
  struct timespec now;

  clock_gettime(CLOCK_MONOTONIC, &now);
  return now.tv_sec + now.tv_nsec / 1e9;
}

void sys_sleep(int msec)
{
  usleep(msec * 1000);
}

/* The process has to end with the activity: starting the game again in it would
   find all variables as the last flight has left them. That needs _exit(), as
   threads of the system are still running, and do not survive an exit(). */
void android_exit(int code)
{
  int i;

  call_activity("quit", NULL);
  for (i = 0; i < 300 && !app->destroyRequested; i++) pump_event(10);
  _exit(code);
}

void restart_program(void)
{
  call_activity("restart", NULL);
  _exit(0);
}

void android_main(struct android_app *state)
{
  char *arguments[] = {"vertigo", NULL};

  app               = state;
  game_looper       = state->looper;
  app->onAppCmd     = handle_command;
  app->onInputEvent = handle_input;
  (*app->activity->vm)->AttachCurrentThread(app->activity->vm, &java, NULL);
  if (chdir(app->activity->internalDataPath) != 0) log_error("Cannot write to the storage of the app");
  touch_load_settings();

  game_main(1, arguments);
  restart_program();                                         /* After a crash: back to the main menu */
}
