/*
    Windows/OpenGL port of the Vertigo flight simulator.
    Joystick. Replaces JOYSTICK.C, which reads the PC game port directly.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <mmsystem.h>

#include "../joystick.h"

/* Similar to what the game port gave, so that the null zone and the
   calibration of the original still make sense */
#define AXIS_MAX    2000
#define AXIS_CENTER (AXIS_MAX / 2)

/* In vertigo.c */
extern int   joyxzero, joyyzero, joy2xzero, throttle_idle, throttle_mil;
extern float joyxgain, joyygain, joy2xgain;

STICK s[1];

static JOYCAPS caps;
static int     device = -1;
static DWORD   last_search;

/* Works for a joystick that Windows has calibrated, until the player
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

static void find_device(void)
{
  JOYINFOEX info;
  UINT      i, n = joyGetNumDevs();

  if (last_search && timeGetTime() - last_search < 1000) return;    /* This is slow */
  last_search = timeGetTime();
  for (i = 0; i < n; i++) {
    info.dwSize  = sizeof(info);
    info.dwFlags = JOY_RETURNALL;
    if (joyGetPosEx(i, &info) == JOYERR_NOERROR &&
        joyGetDevCaps(i, &caps, sizeof(caps)) == JOYERR_NOERROR) {
      device = i;
      return;
    }
  }
}

static Ushort scale_axis(DWORD value, UINT low, UINT high)
{
  if (high <= low || value <= low) return 0;
  if (value >= high) return AXIS_MAX;
  return (Ushort)((unsigned long long)(value - low) * AXIS_MAX / (high - low));
}

/* Returns the channels in the mask that do not work, one bit for each */
unsigned int readjoy(STICK *stick, int joymask)
{
  JOYINFOEX info;
  int       i, working = 3;

  memset(stick, 0, sizeof(*stick));
  stick->a[0] = stick->a[1] = stick->a[2] = AXIS_CENTER;
  stick->a[3] = AXIS_MAX;
  if (device < 0) find_device();
  if (device < 0) return joymask;

  info.dwSize  = sizeof(info);
  info.dwFlags = JOY_RETURNALL;
  if (joyGetPosEx(device, &info) != JOYERR_NOERROR) {
    device = -1;                                     /* Unplugged */
    return joymask;
  }

  stick->a[0] = scale_axis(info.dwXpos, caps.wXmin, caps.wXmax);
  stick->a[1] = scale_axis(info.dwYpos, caps.wYmin, caps.wYmax);
  if (caps.wCaps & JOYCAPS_HASR) {
    stick->a[2] = scale_axis(info.dwRpos, caps.wRmin, caps.wRmax);
    working |= 4;
  }
  if (caps.wCaps & JOYCAPS_HASZ) {
    stick->a[3] = scale_axis(info.dwZpos, caps.wZmin, caps.wZmax);
    working |= 8;
  }
  for (i = 0; i < 4; i++) stick->b[i] = (info.dwButtons >> i) & 1;

  return joymask & ~working;
}

unsigned int polljoy(STICK *stick, int mode, int mask, int nread, int delay)
{
  (void)mode;
  (void)nread;
  (void)delay;
  return readjoy(stick, mask);
}
