/*
    OpenGL port of the Vertigo flight simulator.
    What the game expects from the C library of DJGPP. The project file and
    the makefile include this in front of every source file of the game.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef DJGPP_COMPAT_H
#define DJGPP_COMPAT_H

/* Selects the code for this port in the sources of the game */
#define OPENGL_PORT

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#  include <direct.h>
#  include <io.h>
long random(void);
void srandom(unsigned int seed);
#else
#  include <unistd.h>
#endif

#endif
