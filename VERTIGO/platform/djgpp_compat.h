/*
    Windows/OpenGL port of the Vertigo flight simulator.
    What the game expects from the C library of DJGPP. The project file
    includes this in front of every source file of the game.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef DJGPP_COMPAT_H
#define DJGPP_COMPAT_H

#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

long random(void);
void srandom(unsigned int seed);

#endif
