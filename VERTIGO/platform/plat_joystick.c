/*
    OpenGL port of the Vertigo flight simulator.
    Joystick. Replaces joystick.c, which reads the PC game port directly.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include "../joystick.h"

/* Similar to what the game port gave, so that the null zone and the
   calibration of the original still make sense */
#define AXIS_MAX    2000
#define AXIS_CENTER (AXIS_MAX / 2)

/* In vertigo.c */
extern int   joyxzero, joyyzero, joy2xzero, throttle_idle, throttle_mil;
extern float joyxgain, joyygain, joy2xgain;
extern int   joy_n_sample;

STICK s[1];

/* Works for a joystick that the system has calibrated, until the player
   uses the calibration of the game */
void init_joystick_defaults(void)
{
  joyxzero      = AXIS_CENTER;
  joyyzero      = AXIS_CENTER;
  joy2xzero     = AXIS_CENTER;
  joyxgain      = 300.0f / AXIS_CENTER;
  joyygain      = 300.0f / AXIS_CENTER;
  joy2xgain     = 25.0f / AXIS_CENTER;
  throttle_idle = AXIS_MAX;
  throttle_mil  = 0;
}

static Ushort scale_axis(float value)
{
  if (value <= -1) return 0;
  if (value >= 1)  return AXIS_MAX;
  return (Ushort)((value + 1) * AXIS_CENTER + 0.5f);
}

/* The "noise filter" of the menu: the median of the last 1 to 5 readings, which
   removes single spikes. The game port was read several times in a row, but a USB
   joystick would only repeat itself, so this uses the previous frames instead. */
#define MAX_READINGS 5

static void filter_noise(STICK *stick)
{
  static Ushort history[4][MAX_READINGS];
  static int    filled;
  int           i, j, axis, n = joy_n_sample;

  if (n < 1)            n = 1;
  if (n > MAX_READINGS) n = MAX_READINGS;

  for (axis = 0; axis < 4; axis++) {
    Ushort sorted[MAX_READINGS];

    memmove(history[axis] + 1, history[axis], (MAX_READINGS - 1) * sizeof(Ushort));
    history[axis][0] = stick->a[axis];
    if (!filled)                     /* Otherwise the first medians would be zero */
      for (i = 1; i < MAX_READINGS; i++) history[axis][i] = stick->a[axis];
    for (i = 0; i < n; i++) {
      Ushort value = history[axis][i];
      for (j = i; j > 0 && sorted[j - 1] > value; j--) sorted[j] = sorted[j - 1];
      sorted[j] = value;
    }
    stick->a[axis] = sorted[n / 2];
  }
  filled = 1;
}

/* Returns the channels in the mask that do not work, one bit for each */
unsigned int readjoy(STICK *stick, int joymask)
{
  static unsigned int last_search;
  static int          found;
  JoystickState       state = {0};
  int                 i, working = 3;

  memset(stick, 0, sizeof(*stick));
  stick->a[0] = stick->a[1] = stick->a[2] = AXIS_CENTER;
  stick->a[3] = AXIS_MAX;

  /* Looking for one is slow, so do not do it each frame */
  if (!found && last_search && sys_msec() - last_search < 1000) return joymask;
  last_search = sys_msec();
  found       = sys_read_joystick(&state);
  if (!found) return joymask;

  stick->a[0] = scale_axis(state.x);
  stick->a[1] = scale_axis(state.y);
  if (state.has_rudder) {
    stick->a[2] = scale_axis(state.rudder);
    working |= 4;
  }
  if (state.has_throttle) {
    stick->a[3] = scale_axis(state.throttle);
    working |= 8;
  }
  for (i = 0; i < 4; i++) stick->b[i] = (state.buttons >> i) & 1;
  filter_noise(stick);

  return joymask & ~working;
}

unsigned int polljoy(STICK *stick, int mode, int mask, int nread, int delay)
{
  (void)mode;
  (void)nread;
  (void)delay;
  return readjoy(stick, mask);
}
