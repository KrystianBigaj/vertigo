/*
    OpenGL port of the Vertigo flight simulator.
    Touch controls: a stick, a throttle, a rudder and buttons on top of the
    picture. The first three act as a joystick, and the buttons as a keyboard,
    so the game itself does not know about them.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"
#include "touch.h"

#include <math.h>

#include "../bool.h"
#include "../objects/objects.h"
#include "../vertigo.h"

/* In vertigo.c */
extern DATAFILE      *data;
extern short          current_model, viewpoint;
extern int            poly_plane_id[nmodels];
extern short          njetengines, npropengines, nrocketengines, nguns;
extern jetengine      jengine[maxnjetengines+1];
extern undercarriage  gear[maxngears+maxnhardpts+1];
extern arrestor_hook  hook;
extern a_brake        airbrake;
extern float          throttle, flapresponse, manual_sweep;
extern bool           setgear, sethook, setabrk, whlbrakes, auto_throttle, rcs_control;
extern bool           show_map, show_ctrlpos, detail_jet, detail_prop, DLC_active;
extern bool           engineering_mode, logging;
extern enum HUD_modes HUDmode;

int touch_tilt, touch_left_handed;

/* All sizes are in units. One is 1.25 dp, or 0.2 mm, which makes the letters of
   the game readable. Buttons need about 40 units to be hit without looking. */
#define DP_PER_UNIT    1.25f
#define MIN_HEIGHT     300              /* Smaller phones get smaller units */
#define MARGIN         4
#define GAP            4
#define BUTTON_W       44
#define BUTTON_H       32
#define TOP_H          34
#define FIRE_H         44
#define LEVER_W        42
#define LEVER_MAX_H    230
#define KNOB_H         24
#define RUDDER_H       44
#define RUDDER_TRAVEL  50               /* From the center to full rudder */
#define STICK_TRAVEL   52
#define STICK_KNOB     15
#define PAN_STEP       16               /* One key press each time a finger has moved this far */
#define TAP_DISTANCE   8

#define REPEAT_DELAY   400              /* msec */
#define REPEAT_PERIOD  80
#define TAP_TIME       300

#define TILT_ROLL      (30 * 3.14159265f / 180)      /* What gives full deflection */
#define TILT_PITCH     (25 * 3.14159265f / 180)

/* ---------- Buttons ---------- */

typedef struct Button {
  const char *label, *detail;           /* One or two lines */
  int         key, shifts;              /* What it types */
  int         repeats;                  /* And goes on typing while it is held */
  int       (*shown)(void);             /* NULL if every aircraft has it */
  int       (*lit)(void);               /* For what stays switched on */
  void      (*proc)(void);              /* Instead of a key */
  const char *(*value)(void);           /* Instead of the second line */
} Button;

static int plane_is(int id)      { return poly_plane_id[current_model] == id; }
static int is_f14(void)          { return plane_is(F14); }
static int is_x15(void)          { return plane_is(X15); }
static int is_plane(void)        { return !plane_is(LM); }
static int has_auto_thr(void)    { return plane_is(F14) || plane_is(LM); }
static int has_guns(void)        { return nguns > 0; }
static int has_gear(void)        { return gear[0].downrate > 0; }
static int has_hook(void)        { return hook.exists; }
static int has_flaps(void)       { return flapresponse > 0; }
static int has_airbrake(void)    { return airbrake.area > 0; }
static int has_rocket(void)      { return nrocketengines > 0; }
static int has_engine(void)      { return nrocketengines > 0 || (njetengines > 0 && detail_jet); }
static int has_prop_ctrl(void)   { return npropengines > 0 && detail_prop; }
static int has_spoilers(void)    { return is_f14() && DLC_active; }
static int has_nozzle(void)      { return njetengines > 0 && jengine[0].vectoruplim != jengine[0].vectordnlim; }
static int has_afterburner(void) { return njetengines > 0 && detail_jet && jengine[0].n_abstages > 0; }
static int from_outside(void)    { return viewpoint == 5 || viewpoint == 6; }
static int from_cockpit(void)    { return viewpoint <= 3 || viewpoint == 10; }
static int can_zoom(void)        { return show_map || from_outside(); }

static int gear_lit(void)        { return setgear; }
static int hook_lit(void)        { return sethook; }
static int airbrake_lit(void)    { return setabrk; }
static int brakes_lit(void)      { return whlbrakes; }
static int auto_thr_lit(void)    { return auto_throttle; }
static int rcs_lit(void)         { return rcs_control; }
static int map_lit(void)         { return show_map; }
static int sweep_lit(void)       { return !manual_sweep; }
static int engineering_lit(void) { return engineering_mode; }
static int logging_lit(void)     { return logging; }

static int panel_open;
static int panel_lit(void)       { return panel_open; }
static void toggle_panel(void)   { panel_open = !panel_open; }

static const char *hud_mode_name(void)
{
  switch (HUDmode) {
  case AIRAIR:    return "AIR-AIR";
  case AIRGROUND: return "GROUND";
  case ILS:       return "ILS";
  default:        return "NAV";
  }
}

static void next_hud_mode(void)
{
  switch (HUDmode) {
  case NAVIGATION: key_event(KEY_I, 0);                        break;
  case ILS:        key_event(has_guns() ? KEY_ENTER : KEY_N, 0); break;
  case AIRAIR:     key_event(KEY_BACKSPACE, 0);                break;
  default:         key_event(KEY_N, 0);                        break;
  }
}

/* The ones worth a button of their own. The others are in the panel. */
void touch_next_view(void)
{
  switch (viewpoint) {
  case 0:
  case 10: key_event(KEY_END, 0);    break;              /* Trail */
  case 5:  key_event(KEY_INSERT, 0); break;              /* Around the aircraft */
  case 6:  key_event(KEY_HOME, 0);   break;              /* Tower or carrier */
  default: key_event(KEY_UP, 0);     break;              /* Cockpit */
  }
}

static void center_tilt(void);

#define SHIFT KB_SHIFT_FLAG
#define CTRL  KB_CTRL_FLAG
#define ALT   KB_ALT_FLAG

static const Button
  menu_button    = {"MENU",   NULL,      KEY_ESC},
  pause_button   = {"PAUSE",  NULL,      KEY_P},
  view_button    = {"VIEW",   NULL,      .proc = touch_next_view},
  map_button     = {"MAP",    NULL,      KEY_M, .lit = map_lit},
  more_button    = {"MORE",   NULL,      .proc = toggle_panel, .lit = panel_lit},
  fire_button    = {"FIRE",   NULL,      .shown = has_guns},
  center_button  = {"CENTER", "TILT",    .proc = center_tilt},

  gear_button    = {"GEAR",   NULL,      KEY_G, .shown = has_gear, .lit = gear_lit},
  hook_button    = {"HOOK",   NULL,      KEY_H, .shown = has_hook, .lit = hook_lit},
  flaps_up       = {"FLAPS",  "UP",      .shown = has_flaps},       /* See press_button() */
  flaps_down     = {"FLAPS",  "DOWN",    .shown = has_flaps},
  air_brake      = {"AIR",    "BRAKE",   KEY_B, .shown = has_airbrake, .lit = airbrake_lit},
  wheel_brake    = {"WHEEL",  "BRAKE",   KEY_W, .shown = is_plane, .lit = brakes_lit},
  trim_down      = {"TRIM",   "NOSE DN", KEY_UP,   SHIFT, .repeats = 1},
  trim_up        = {"TRIM",   "NOSE UP", KEY_DOWN, SHIFT, .repeats = 1},

  hud_button     = {"HUD",    NULL,      .proc = next_hud_mode, .value = hud_mode_name},
  target_button  = {"NEXT",   "TARGET",  KEY_T, SHIFT, .shown = has_guns},
  waypoint_button = {"NEXT",  "WAYPT",   KEY_W, SHIFT},
  auto_thr       = {"AUTO",   "THROTTLE", KEY_T, .shown = has_auto_thr, .lit = auto_thr_lit},
  ignition       = {"ENGINE", "ON-OFF",  KEY_E, .shown = has_rocket},
  thrusters      = {"RCS",    NULL,      KEY_R, .shown = is_x15, .lit = rcs_lit},
  nozzle_up      = {"NOZZLE", "UP",      KEY_F10, SHIFT, .repeats = 1, .shown = has_nozzle},
  nozzle_down    = {"NOZZLE", "DOWN",    KEY_F11, SHIFT, .repeats = 1, .shown = has_nozzle},
  rpm_down       = {"PROP",   "RPM -",   KEY_F2, CTRL, .repeats = 1, .shown = has_prop_ctrl},
  rpm_up         = {"PROP",   "RPM +",   KEY_F3, CTRL, .repeats = 1, .shown = has_prop_ctrl},
  zoom_out       = {"ZOOM",   "-",       KEY_MINUS_PAD, .repeats = 1, .shown = can_zoom},
  zoom_in        = {"ZOOM",   "+",       KEY_PLUS_PAD,  .repeats = 1, .shown = can_zoom};

/* The panel has everything else that the keyboard can do */
#define PANEL_COLUMNS 8

typedef struct PanelRow {
  const char *title;
  int       (*shown)(void);
  Button      buttons[PANEL_COLUMNS];
} PanelRow;

static const PanelRow panel_rows[] = {
  {"VIEW", NULL, {
    {"AHEAD",   NULL,       KEY_UP},
    {"LEFT",    NULL,       KEY_LEFT},
    {"RIGHT",   NULL,       KEY_RIGHT},
    {"BEHIND",  NULL,       KEY_DOWN},
    {"TRAIL",   NULL,       KEY_END},
    {"AROUND",  NULL,       KEY_INSERT},
    {"TOWER",   "CARRIER",  KEY_HOME},
    {"TARGET",  "PADLOCK",  KEY_ASTERISK}}},
  {"DISPLAY", NULL, {
    {"HUD",     "COLOR/OFF", KEY_H, ALT},
    {"GAUGES",  NULL,       KEY_I, SHIFT},
    {"COCKPIT", NULL,       KEY_D},
    {"OWN",     "AIRCRAFT", KEY_D, SHIFT},
    {"STICK",   "POSITION", KEY_J},
    {"TARGET",  "OUTSIDE",  KEY_SLASH_PAD},
    {"PREV",    "WAYPT",    KEY_W, ALT}}},
  {"TRIM", NULL, {
    {"NOSE",    "DOWN",     KEY_UP,    SHIFT, .repeats = 1},
    {"NOSE",    "UP",       KEY_DOWN,  SHIFT, .repeats = 1},
    {"ROLL",    "LEFT",     KEY_LEFT,  SHIFT, .repeats = 1},
    {"ROLL",    "RIGHT",    KEY_RIGHT, SHIFT, .repeats = 1},
    {"RUDDER",  "LEFT",     KEY_LEFT,  ALT,   .repeats = 1},
    {"RUDDER",  "RIGHT",    KEY_RIGHT, ALT,   .repeats = 1}}},
  {"WINGS", is_f14, {
    {"SWEEP",   "AUTO",     KEY_S, .lit = sweep_lit},
    {"SWEEP",   "20",       KEY_F9},
    {"SWEEP",   "-5",       KEY_F10, .repeats = 1},
    {"SWEEP",   "+5",       KEY_F11, .repeats = 1},
    {"SWEEP",   "68",       KEY_F12},
    {"SPOILER", "-",        KEY_Q, .repeats = 1, .shown = has_spoilers},
    {"SPOILER", "+",        KEY_A, .repeats = 1, .shown = has_spoilers}}},
  {"NOZZLE", has_nozzle, {
    {"AFT",     NULL,       KEY_F9},
    {"UP 15",   NULL,       KEY_F10, .repeats = 1},
    {"DOWN 15", NULL,       KEY_F11, .repeats = 1},
    {"DOWN",    NULL,       KEY_F12}}},
  {"PROPELLER", has_prop_ctrl, {
    {"LOW",     "RPM",      KEY_F1, CTRL},
    {"HIGH",    "RPM",      KEY_F4, CTRL}}},
  {"SPECIAL", NULL, {
    {"ENGINE",  "START",    KEY_E, .shown = has_engine},
    {"REFUEL",  NULL,       KEY_R, SHIFT},
    {"ENGINE",  "FAILURE",  KEY_F, SHIFT, .shown = is_plane},
    {"ENGIN.",  "MODE",     KEY_E, SHIFT, .lit = engineering_lit},
    {"RECORD",  "TO FILE",  KEY_L, SHIFT, .lit = logging_lit},
    {"END",     "FLIGHT",   KEY_X, ALT}}},
};
#define PANEL_ROWS ((int)(sizeof(panel_rows) / sizeof(panel_rows[0])))

/* ---------- Where things are ---------- */

typedef enum { NOTHING, STICK, LEVER, RUDDER, BUTTON, VIEW } Role;

typedef struct Box { float x, y, w, h; } Box;

typedef struct Control {
  const Button *button;
  Box           box;
} Control;

#define MAX_CONTROLS 96

static Control controls[MAX_CONTROLS];                  /* The last one is on top */
static int     ncontrols, npanel;                       /* The panel comes last */
static Box     stick_box, lever_box, rudder_box, panel_box;
static float   unit = 1;                                /* Window pixels */
static float   safe_left, safe_top, safe_right, safe_bottom;
static float   corner_w;                                /* Of the buttons in the upper left corner */

static int inside(const Box *b, float x, float y)
{
  return x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h;
}

static void place(const Button *button, float x, float y, float w, float h)
{
  Control *c;

  if (ncontrols == MAX_CONTROLS || (button->shown && !button->shown())) return;
  c = controls + ncontrols++;
  c->button = button;
  c->box    = (Box){x, y, w, h};
}

static void place_row(const Button **buttons, int n, float x, float y, float h)
{
  int i;

  for (i = 0; i < n; i++, x += BUTTON_W + GAP)
    if (buttons[i]) place(buttons[i], x, y, BUTTON_W, h);
}

static void place_panel(void)
{
  float cell_w = BUTTON_W + 2, cell_h = BUTTON_H - 4, title_w = 52;
  int   row, column, nrows = 0;

  panel_box.w = title_w + PANEL_COLUMNS * (cell_w + 2) + 6;
  for (row = 0; row < PANEL_ROWS; row++)
    if (!panel_rows[row].shown || panel_rows[row].shown()) nrows++;
  panel_box.h = nrows * (cell_h + GAP) + GAP + 4;
  panel_box.x = (safe_left + safe_right - panel_box.w) / 2;
  panel_box.y = (safe_top + safe_bottom - panel_box.h) / 2;

  nrows = 0;
  for (row = 0; row < PANEL_ROWS; row++) {
    const PanelRow *r = panel_rows + row;
    if (r->shown && !r->shown()) continue;
    for (column = 0; column < PANEL_COLUMNS && r->buttons[column].label; column++)
      place(r->buttons + column, panel_box.x + title_w + column * (cell_w + 2),
            panel_box.y + GAP + 2 + nrows * (cell_h + GAP), cell_w, cell_h);
    nrows++;
  }
}

static void mirror(Box *b)
{
  b->x = safe_left + safe_right - b->x - b->w;
}

/* Everything is done again for each frame. That costs nothing, and follows the
   window, the aircraft and the settings. */
static void place_controls(void)
{
  const Button *left_grid[4][2]  = {{&gear_button, &hook_button}, {&flaps_up, &flaps_down},
                                    {&air_brake, &wheel_brake}, {&trim_down, &trim_up}};
  const Button *right_grid[4][3] = {{&view_button, &map_button, &more_button},
                                    {&hud_button, &target_button, &waypoint_button},
                                    {NULL, NULL, NULL}, {NULL, NULL, NULL}};
  int   w, h, left, top, right, bottom, i;
  float x, y, y_low;

  sys_window_size(&w, &h);
  sys_safe_area(&left, &top, &right, &bottom);
  unit = sys_pixels_per_dp() * DP_PER_UNIT;
  if ((h - top - bottom) / unit < MIN_HEIGHT) unit = (float)(h - top - bottom) / MIN_HEIGHT;
  if (unit <= 0) unit = 1;
  safe_left   = left / unit + MARGIN;
  safe_top    = top / unit + MARGIN;
  safe_right  = (w - right) / unit - MARGIN;
  safe_bottom = (h - bottom) / unit - MARGIN;
  ncontrols   = 0;

  /* The left thumb: throttle, rudder, and what is used often while flying */
  x          = safe_left + LEVER_W + GAP + 4;
  rudder_box = (Box){safe_left, safe_bottom - RUDDER_H, LEVER_W + GAP + 4 + 2 * BUTTON_W + GAP, RUDDER_H};
  y_low      = rudder_box.y - GAP;

  lever_box.w = LEVER_W;
  lever_box.h = y_low - (safe_top + TOP_H + GAP);
  if (lever_box.h > LEVER_MAX_H) lever_box.h = LEVER_MAX_H;
  lever_box.x = safe_left;
  lever_box.y = y_low - lever_box.h;

  place(&menu_button, safe_left, safe_top, BUTTON_W + 6, TOP_H);
  place(&pause_button, safe_left + BUTTON_W + 6 + GAP, safe_top, BUTTON_W + 6, TOP_H);
  place(&fire_button, x, y_low - FIRE_H, 2 * BUTTON_W + GAP, FIRE_H);
  for (i = 3; i >= 0; i--)
    place_row(left_grid[i], 2, x, y_low - FIRE_H - (4 - i) * (BUTTON_H + GAP), BUTTON_H);

  /* The right thumb: the stick, and switches above it */
  if (is_f14())             right_grid[2][0] = &auto_thr;
  else if (plane_is(LM))  { right_grid[2][0] = &ignition;  right_grid[2][1] = &auto_thr; }
  else if (has_rocket())  { right_grid[2][0] = &ignition;  right_grid[2][1] = &thrusters; }
  else if (has_nozzle())  { right_grid[2][0] = &nozzle_up; right_grid[2][1] = &nozzle_down; }
  else if (npropengines)  { right_grid[2][0] = &rpm_down;  right_grid[2][1] = &rpm_up; }
  right_grid[3][1] = &zoom_out;
  right_grid[3][2] = &zoom_in;

  x = safe_right - 3 * BUTTON_W - 2 * GAP;
  y = safe_top;
  for (i = 0; i < 4; i++) {
    place_row(right_grid[i], 3, x, y, i ? BUTTON_H : TOP_H);
    y += (i ? BUTTON_H : TOP_H) + GAP;
  }

  stick_box = (Box){safe_right - 2 * STICK_TRAVEL - 6, safe_bottom - 2 * STICK_TRAVEL - 6,
                    2 * STICK_TRAVEL, 2 * STICK_TRAVEL};
  if (touch_tilt) {
    x = safe_right - 2 * BUTTON_W - GAP;
    place(&fire_button, x, safe_bottom - 60, 2 * BUTTON_W + GAP, 60);
    place(&center_button, x, safe_bottom - 60 - GAP - BUTTON_H, 2 * BUTTON_W + GAP, BUTTON_H);
  }

  corner_w = 2 * (BUTTON_W + 6) + GAP;
  if (touch_left_handed) {
    corner_w = 3 * BUTTON_W + 2 * GAP;
    for (i = 0; i < ncontrols; i++) mirror(&controls[i].box);
    mirror(&stick_box);
    mirror(&lever_box);
    mirror(&rudder_box);
  }

  npanel = 0;
  if (panel_open) {
    i = ncontrols;
    place_panel();
    npanel = ncontrols - i;
  }
}

float touch_message_x(void)
{
  float scale, left, upper, x;

  screen_transform(&scale, &left, &upper);
  x = ((safe_left + corner_w + GAP) * unit - left) / scale;
  return x > 5 ? x : 5;
}

/* ---------- Fingers ---------- */

typedef struct Finger {
  Role          role;                                   /* Keeps it until it is lifted */
  const Button *button;
  float         x, y, start_x, start_y;
  float         offset;                                 /* From the finger to the throttle */
  unsigned int  since, next_repeat;
} Finger;

static Finger fingers[MAX_FINGERS];
static float  lever;                                    /* 0 to 1 */
static float  pan_x, pan_y, pinch;                      /* What has not become a key press yet */
static float  neutral_pitch;
static int    neutral_known;

static Finger *find_finger(Role role)
{
  int i;
  for (i = 0; i < MAX_FINGERS; i++)
    if (fingers[i].role == role) return fingers + i;
  return NULL;
}

static int is_held(const Button *button)
{
  int i;
  for (i = 0; i < MAX_FINGERS; i++)
    if (fingers[i].role == BUTTON && fingers[i].button == button) return 1;
  return 0;
}

static float limit(float value, float low, float high)
{
  return value < low ? low : value > high ? high : value;
}

static void press_button(const Button *b)
{
  static const int flap_keys[4] = {KEY_F5, KEY_F6, KEY_F7, KEY_F8};       /* 0, 8, 16, 24 degrees */
  extern float     setflap;
  int              step = (int)(setflap / 8 + 0.5f);

  if (b == &flaps_up || b == &flaps_down) {
    step += b == &flaps_down ? 1 : -1;
    if (step >= 0 && step < 4) key_event(flap_keys[step], 0);
  }
  else if (b->proc) b->proc();
  else if (b->key)  key_event(b->key, b->shifts);
}

static float lever_travel(void)
{
  return lever_box.h - KNOB_H;
}

static float lever_y(void)                              /* The middle of its handle */
{
  return lever_box.y + KNOB_H / 2 + (1 - lever) * lever_travel();
}

static void set_lever(float y)
{
  lever = limit(1 - (y - lever_box.y - KNOB_H / 2) / lever_travel(), 0, 1);
}

void touch_move_throttle(float change)
{
  lever = limit(lever + change, 0, 1);
}

static const Control *control_at(float x, float y)
{
  int i;
  for (i = ncontrols - 1; i >= 0; i--) {
    if (npanel && i < ncontrols - npanel && inside(&panel_box, x, y)) return NULL;
    if (inside(&controls[i].box, x, y)) return controls + i;
  }
  return NULL;
}

static void finger_down(Finger *f)
{
  const Control *c = control_at(f->x, f->y);
  Box            zone;

  f->start_x = f->x;
  f->start_y = f->y;
  f->since   = sys_msec();
  f->role    = NOTHING;

  if (c) {
    f->role        = BUTTON;
    f->button      = c->button;
    f->next_repeat = f->since + REPEAT_DELAY;
    press_button(c->button);
    /* What is pressed only once closes the panel, so that one can see what it did */
    if (npanel && c >= controls + ncontrols - npanel && !c->button->repeats) panel_open = 0;
    return;
  }
  if (panel_open) {
    if (!inside(&panel_box, f->x, f->y)) panel_open = 0;
    return;
  }
  if (inside(&lever_box, f->x, f->y)) {
    if (find_finger(LEVER)) return;
    f->role   = LEVER;
    f->offset = lever_y() - f->y;
    if (fabsf(f->offset) > KNOB_H) f->offset = 0;        /* Not on the handle: it comes to the finger */
    /* A hand on the throttle takes over from the automatic, as in the aircraft */
    if (auto_throttle) key_event(KEY_T, 0);
    set_lever(f->y + f->offset);
    return;
  }
  if (inside(&rudder_box, f->x, f->y)) {
    if (!find_finger(RUDDER)) f->role = RUDDER;
    return;
  }

  /* The stick is where the thumb comes down, as nobody looks at it. Starting
     from a fixed center instead would begin each time with a jump. */
  zone = (Box){stick_box.x - 50, stick_box.y - 20, stick_box.w + 100, stick_box.h + 60};
  if (!touch_tilt && inside(&zone, f->x, f->y)) {
    if (!find_finger(STICK)) f->role = STICK;
    return;
  }
  f->role = VIEW;
  pan_x = pan_y = pinch = 0;
}

static Finger *other_view_finger(const Finger *f)
{
  int i;
  for (i = 0; i < MAX_FINGERS; i++)
    if (fingers + i != f && fingers[i].role == VIEW) return fingers + i;
  return NULL;
}

/* One finger turns the view, two change the distance */
static void move_view(Finger *f, float old_x, float old_y)
{
  const Finger *other = other_view_finger(f);

  if (other) {
    float before = hypotf(old_x - other->x, old_y - other->y);
    float now    = hypotf(f->x - other->x, f->y - other->y);
    float step   = logf(1.5f);                          /* As much as one key press */

    if (!can_zoom() || before < 1 || now < 1) return;
    for (pinch += logf(now / before); pinch >  step; pinch -= step) key_event(KEY_PLUS_PAD, 0);
    for (                           ; pinch < -step; pinch += step) key_event(KEY_MINUS_PAD, 0);
    return;
  }

  if (show_map || !(from_outside() || from_cockpit())) return;
  pan_x += f->x - old_x;
  pan_y += f->y - old_y;
  /* As if the finger held on to what is outside */
  for (; pan_x >  PAN_STEP; pan_x -= PAN_STEP) key_event(KEY_4_PAD, 0);
  for (; pan_x < -PAN_STEP; pan_x += PAN_STEP) key_event(KEY_6_PAD, 0);
  for (; pan_y >  PAN_STEP; pan_y -= PAN_STEP) key_event(KEY_8_PAD, 0);
  for (; pan_y < -PAN_STEP; pan_y += PAN_STEP) key_event(KEY_2_PAD, 0);
}

static int was_tap(const Finger *f)
{
  return sys_msec() - f->since <= TAP_TIME && fabsf(f->x - f->start_x) <= TAP_DISTANCE &&
         fabsf(f->y - f->start_y) <= TAP_DISTANCE;
}

static void view_finger_up(const Finger *f)
{
  static unsigned int last_tap;
  unsigned int        now = sys_msec();

  if (!was_tap(f)) return;
  if (now - last_tap < 2 * TAP_TIME && from_cockpit() && !show_map) {
    key_event(KEY_5_PAD, 0);                            /* Two taps: look ahead again */
    last_tap = 0;
  }
  else last_tap = now;
}

void touch_finger(int finger, int phase, float x, float y)
{
  Finger *f = fingers + finger;
  float   old_x = f->x, old_y = f->y;

  f->x = x / unit;
  f->y = y / unit;
  switch (phase) {
  case FINGER_DOWN:
    finger_down(f);
    break;
  case FINGER_MOVE:
    if (f->role == LEVER) set_lever(f->y + f->offset);
    if (f->role == VIEW)  move_view(f, old_x, old_y);
    break;
  case FINGER_UP:
    if (f->role == VIEW) view_finger_up(f);
    f->role = NOTHING;
    break;
  }
}

/* All of the screen is there to turn the view */
void touch_view_finger(int finger, int phase, float x, float y)
{
  Finger *f = fingers + finger;
  float   old_x = f->x, old_y = f->y;

  f->x = x / unit;
  f->y = y / unit;
  switch (phase) {
  case FINGER_DOWN:
    f->start_x = f->x;
    f->start_y = f->y;
    f->since   = sys_msec();
    f->role    = VIEW;
    pan_x = pan_y = pinch = 0;
    break;
  case FINGER_MOVE:
    if (f->role == VIEW) move_view(f, old_x, old_y);
    break;
  case FINGER_UP:
    if (f->role == VIEW && was_tap(f)) key_event(KEY_SPACE, 0);
    f->role = NOTHING;
    break;
  }
}

void touch_update(void)
{
  unsigned int now = sys_msec();
  int          i;

  for (i = 0; i < MAX_FINGERS; i++) {
    Finger *f = fingers + i;
    if (f->role == BUTTON && f->button->repeats && (int)(now - f->next_repeat) >= 0) {
      f->next_repeat = now + REPEAT_PERIOD;
      press_button(f->button);
    }
  }
  /* The handle shows what the automatic does, and stays there when it is switched off */
  if (auto_throttle && !find_finger(LEVER)) lever = limit(throttle / 100, 0, 1);
}

/* ---------- As a joystick ---------- */

static float tilt_pitch(const float up[3])
{
  return atan2f(up[2], up[1]);
}

static void center_tilt(void)
{
  neutral_known = 0;
}

/* Turn the phone like a steering wheel to roll. Move its upper edge away or
   towards you for the elevator. */
static void read_tilt(JoystickState *state)
{
  float up[3], length, change;

  if (!sys_read_tilt(up)) return;
  length = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
  if (length < 1) return;                               /* Falling */
  if (!neutral_known) {
    /* However the player holds it now is the middle */
    neutral_known = 1;
    neutral_pitch = tilt_pitch(up);
  }
  change   = remainderf(tilt_pitch(up) - neutral_pitch, 2 * 3.14159265f);
  state->x = limit(-asinf(limit(up[0] / length, -1, 1)) / TILT_ROLL, -1, 1);
  state->y = limit(-change / TILT_PITCH, -1, 1);
}

void touch_read_joystick(JoystickState *state)
{
  const Finger *stick  = find_finger(STICK);
  const Finger *rudder = find_finger(RUDDER);

  memset(state, 0, sizeof(*state));
  if (touch_tilt) read_tilt(state);
  if (stick) {
    state->x = limit((stick->x - stick->start_x) / STICK_TRAVEL, -1, 1);
    state->y = limit((stick->y - stick->start_y) / STICK_TRAVEL, -1, 1);
  }
  if (rudder) state->rudder = limit((rudder->x - rudder->start_x) / RUDDER_TRAVEL, -1, 1);
  state->has_rudder   = 1;
  state->has_throttle = 1;
  /* The game switches the automatic throttle of the F-14 off when the lever is close
     to one of its ends, as a sign that the pilot wants something else. This lever
     follows the automatic, and would switch it off without the pilot. */
  state->throttle     = auto_throttle ? limit(lever, 0.12f, 0.78f) : lever;
  state->throttle     = 1 - 2 * state->throttle;        /* Forward is negative, as on a joystick */
  state->buttons      = is_held(&fire_button);
}

void touch_begin_flight(void)
{
  static int started;

  if (!started) {
    /* A flight that begins in the air has the engine running. With an afterburner,
       full power without it is at 70 percent of the way: see updaterpm(). */
    started = 1;
    lever   = limit(throttle / 100 * (has_afterburner() ? 0.70f : 1), 0, 1);
  }
  if (touch_tilt) show_ctrlpos = true;                  /* There is no stick to look at */
  sys_enable_tilt(touch_tilt);
  center_tilt();
}

void touch_end_flight(void)
{
  int i;

  for (i = 0; i < MAX_FINGERS; i++) fingers[i].role = NOTHING;
  panel_open = 0;
  sys_enable_tilt(0);
}

/* ---------- Drawing ---------- */

#define GREEN_LIGHT makecol(190, 255, 200)
#define FACE        SEE_THROUGH(makecol(0, 24, 12), 62)
#define FACE_LIT    SEE_THROUGH(makecol(20, 150, 60), 35)
#define FACE_HELD   SEE_THROUGH(makecol(150, 255, 170), 50)
#define FACE_FIRE   SEE_THROUGH(makecol(170, 20, 10), 50)
#define EDGE        SEE_THROUGH(GREEN_LIGHT, 45)
#define PANEL_FACE  SEE_THROUGH(makecol(0, 16, 10), 22)

static BITMAP *canvas;

/* Unlike rectfill(), this can be thinner than one unit */
static void fill(float x, float y, float w, float h, int color)
{
  float corners[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
  polygon(canvas, 4, corners, color);
}

static void frame(const Box *b, int color)
{
  const float t = 0.7f;

  fill(b->x, b->y, b->w, t, color);
  fill(b->x, b->y + b->h - t, b->w, t, color);
  fill(b->x, b->y + t, t, b->h - 2 * t, color);
  fill(b->x + b->w - t, b->y + t, t, b->h - 2 * t, color);
}

static const FONT *get_font(const char *name)
{
  const DATAFILE *entry = data ? find_datafile_object(data, name) : NULL;
  return entry ? entry->dat : font;
}

static void centered(const FONT *f, const char *text, float x, float y, int color)
{
  if (f) textout(canvas, f, text, x - text_length(f, text) / 2.0f, y, color);
}

static void draw_button(const Control *c)
{
  const Button *b      = c->button;
  const Box    *box    = &c->box;
  const char   *detail = b->value ? b->value() : b->detail;
  const FONT   *large  = get_font("fnt7x8"), *small = get_font("fnt5x6");
  const FONT   *f      = large && text_length(large, b->label) > box->w - 3 ? small : large;
  float         x      = box->x + box->w / 2, y = box->y + box->h / 2;

  fill(box->x, box->y, box->w, box->h,
       is_held(b) ? FACE_HELD : b == &fire_button ? FACE_FIRE : b->lit && b->lit() ? FACE_LIT : FACE);
  frame(box, EDGE);
  if (detail) {
    centered(f, b->label, x, y - 9, GREEN_LIGHT);
    centered(small, detail, x, y + 3, GREEN_LIGHT);
  }
  else centered(f, b->label, x, y - 4, GREEN_LIGHT);
}

static void draw_lever(void)
{
  const Box *b = &lever_box;
  float      x = b->x + b->w / 2, y = lever_y();
  Box        handle = {b->x + 4, y - KNOB_H / 2, b->w - 8, KNOB_H};
  int        i;

  fill(b->x, b->y, b->w, b->h, FACE);
  frame(b, EDGE);
  fill(x - 2, b->y + KNOB_H / 2, 4, lever_travel(), SEE_THROUGH(makecol(0, 0, 0), 30));
  for (i = 0; i <= 4; i++)
    fill(b->x + 5, b->y + KNOB_H / 2 + lever_travel() * i / 4 - 0.4f, b->w - 10, 0.8f, EDGE);
  if (has_afterburner()) {
    /* Full power without it is at 70 percent, and it lights up at 75 */
    float limit_y = b->y + KNOB_H / 2 + 0.27f * lever_travel();
    fill(b->x + 1, b->y + 1, b->w - 2, limit_y - b->y, SEE_THROUGH(makecol(255, 120, 0), 70));
    centered(get_font("fnt5x6"), "AB", x, b->y + 4, GREEN_LIGHT);
  }
  fill(handle.x, handle.y, handle.w, handle.h,
       find_finger(LEVER) ? SEE_THROUGH(makecol(190, 255, 200), 15) : SEE_THROUGH(makecol(120, 190, 135), 20));
  frame(&handle, GREEN_LIGHT);
  centered(get_font("fnt5x6"), auto_throttle ? "AUTO" : "THR", x, y - 3, makecol(0, 40, 15));
}

static void draw_rudder(void)
{
  const Finger *f = find_finger(RUDDER);
  const Box    *b = &rudder_box;
  float         x = b->x + b->w / 2;
  Box           handle = {x - 15, b->y + 5, 30, b->h - 10};

  if (f) handle.x += limit((f->x - f->start_x) / RUDDER_TRAVEL, -1, 1) * RUDDER_TRAVEL;
  fill(b->x, b->y, b->w, b->h, FACE);
  frame(b, EDGE);
  fill(x - RUDDER_TRAVEL, b->y + b->h / 2 - 2, 2 * RUDDER_TRAVEL, 4, SEE_THROUGH(makecol(0, 0, 0), 30));
  fill(x - 0.4f, b->y + 3, 0.8f, b->h - 6, EDGE);
  fill(handle.x, handle.y, handle.w, handle.h,
       f ? SEE_THROUGH(makecol(190, 255, 200), 15) : SEE_THROUGH(makecol(120, 190, 135), 45));
  frame(&handle, GREEN_LIGHT);
  centered(get_font("fnt4x5"), "RUDDER", handle.x + handle.w / 2, handle.y + handle.h / 2 - 2,
           makecol(0, 40, 15));
}

static void draw_stick(void)
{
  const Finger *f = find_finger(STICK);
  Box           b = stick_box;
  float         x = b.x + b.w / 2, y = b.y + b.h / 2;
  float         dx = 0, dy = 0;

  if (f) {
    dx  = limit(f->x - f->start_x, -STICK_TRAVEL, STICK_TRAVEL);
    dy  = limit(f->y - f->start_y, -STICK_TRAVEL, STICK_TRAVEL);
    b.x += f->start_x - x;
    b.y += f->start_y - y;
    x   = f->start_x;
    y   = f->start_y;
  }
  fill(b.x, b.y, b.w, b.h, SEE_THROUGH(makecol(0, 24, 12), 75));
  frame(&b, EDGE);
  fill(b.x, y - 0.4f, b.w, 0.8f, EDGE);
  fill(x - 0.4f, b.y, 0.8f, b.h, EDGE);
  circlefill(canvas, x + dx, y + dy, STICK_KNOB,
             f ? SEE_THROUGH(makecol(190, 255, 200), 25) : SEE_THROUGH(makecol(120, 190, 135), 50));
  circle(canvas, x + dx, y + dy, STICK_KNOB, GREEN_LIGHT);
}

static void draw_panel(void)
{
  float y = panel_box.y + GAP + 2;
  int   row, i;

  fill(panel_box.x, panel_box.y, panel_box.w, panel_box.h, PANEL_FACE);
  frame(&panel_box, EDGE);
  for (row = 0; row < PANEL_ROWS; row++) {
    if (panel_rows[row].shown && !panel_rows[row].shown()) continue;
    textout(canvas, get_font("fnt5x6"), panel_rows[row].title, panel_box.x + 5, y + 11, GREEN_LIGHT);
    y += BUTTON_H - 4 + GAP;
  }
  for (i = ncontrols - npanel; i < ncontrols; i++) draw_button(controls + i);
}

void touch_draw(Layer *layer, int flying, int waiting, int watching)
{
  int i;

  if (!canvas) canvas = create_bitmap(1, 1);
  if (!canvas) exit(1);
  canvas->is_page = 0;
  reset_bitmap(canvas);
  place_controls();

  if (flying) {
    draw_lever();
    draw_rudder();
    if (!touch_tilt) draw_stick();
    for (i = 0; i < ncontrols - npanel; i++) draw_button(controls + i);
    if (npanel) draw_panel();
  }
  else if (waiting) {
    /* The game waits for a key */
    Box b = {(safe_left + safe_right) / 2 - 110, safe_bottom - 60, 220, 30};
    fill(b.x, b.y, b.w, b.h, PANEL_FACE);
    frame(&b, EDGE);
    centered(get_font("fnt7x8"), "Touch the screen to continue", b.x + b.w / 2, b.y + (watching ? 5 : 11), GREEN_LIGHT);
    if (watching)
      centered(get_font("fnt5x6"), "Drag to look around, two fingers to zoom", b.x + b.w / 2, b.y + 18, GREEN_LIGHT);
  }

  layer->bmp        = canvas;
  layer->scale      = unit;
  layer->offset_x   = 0;
  layer->offset_y   = 0;
  layer->brightness = 1;
}

/* ---------- Settings ---------- */

/* Not in the file of the game, whose format is the same on all systems */
#define SETTINGS_FILE "touch.cfg"

void touch_load_settings(void)
{
  FILE *fp = fopen(SETTINGS_FILE, "r");
  int   tilt, left_handed;

  if (!fp) return;
  if (fscanf(fp, "tilt %d left_handed %d", &tilt, &left_handed) == 2) {
    touch_tilt        = tilt != 0;
    touch_left_handed = left_handed != 0;
  }
  fclose(fp);
}

void touch_save_settings(void)
{
  FILE *fp = fopen(SETTINGS_FILE, "w");

  if (!fp) return;
  fprintf(fp, "tilt %d left_handed %d\n", touch_tilt, touch_left_handed);
  fclose(fp);
}
