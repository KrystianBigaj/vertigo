/*
    OpenGL port of the Vertigo flight simulator.
    What the menus of the game can set for the touch controls.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef PLATFORM_TOUCH_H
#define PLATFORM_TOUCH_H

extern int touch_tilt;                /* The stick is the tilt of the phone */
extern int touch_left_handed;         /* Stick on the left, throttle on the right */

/* Where a text at the upper edge of the game screen can begin, in screen pixels */
float touch_message_x(void);

void touch_load_settings(void);
void touch_save_settings(void);

/* Ends the program and starts it again, with the main menu. The game keeps its
   state in global variables, and was never made for a second flight. */
void restart_program(void);

#endif
