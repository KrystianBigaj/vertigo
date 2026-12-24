/*
    Windows/OpenGL port of the Vertigo flight simulator.

    This is NOT the CGUI library. It declares the small part of the CGUI API
    that Vertigo uses, implemented by plat_gui.c in this directory.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef PLATFORM_CGUI_H
#define PLATFORM_CGUI_H

#include "allegro.h"

#define nouse                         /* Marks unused parameters */

#define ADAPTIVE   -1                 /* Size: as large as the contents need */

/* Positions. Combine one of the first two with the others. */
#define DOWNLEFT   0x01               /* Starts a new row */
#define RIGHT      0x02               /* To the right of the previous object */
#define ALIGNRIGHT 0x10
#define FILLSPACE  0x20

/* Window attributes */
#define W_FLOATING 1

/* Container types */
#define CT_BORDER  1

/* Radio button directions */
#define R_VERTICAL   0
#define R_HORIZONTAL 1

/* Edit box data types */
#define FINT   0
#define FFLOAT 1

/* Sliders */
#define SL_SCALE 1
#define SL_LABEL 2

/* Text boxes. The lowest bits are the left margin. */
#define TB_TEXTFILE   0x0100
#define TB_FRAMESINK  0x0200
#define TB_FRAMERAISE 0x0400
#define TB_PREFORMAT  0x0800
#define TB_LINEFEED_  0x1000

typedef void (*GuiProc)(void *data);
typedef void (*GuiTextProc)(void *data, char *text);

int   InitCgui(int w, int h, int depth);
void  DeInitCgui(void);
void  SetCguiColors(int scheme);
FONT *GetCguiFont(void);
void  SetCguiFont(FONT *f);

/* Dialogs. Only the last one opened takes input. */
int  MkDialogue(int size, const char *title, int attributes);
void DisplayWin(void);
void CloseWin(void *unused);
void ProcessEvents(void);
void StopProcessEvents(void);
void GenEvent(GuiProc proc, void *data, int msec, int unused);

/* Menus */
void MakeMenuBar(void);
void MkMenuBarItem(const char *text, GuiProc open, void *data);
void EndMenu(void);
void MkMenuItem(int disabled, const char *text, const char *hint, GuiProc proc, void *data);

/* Objects. The functions that return an int return the id of the object. */
int  StartContainer(int pos, int size, const char *title, int type);
void EndContainer(void);
int  AddTag(int pos, const char *text);
int  AddButton(int pos, const char *text, GuiProc proc, void *data);
int  AddCheck(int pos, const char *text, int *value);
int  MkRadioContainer(int pos, int *value, int direction);
int  AddRadioButton(const char *text);
void EndRadioContainer(void);
int  AddDropDownS(int pos, int width, const char *text, int *value, const char **choices, int n);
void HookSpinButtons(int id, int *value, int step, int big_step, int min, int max);
int  AddEditBox(int pos, int width, const char *text, int type, int unused, void *value);
int  AddSlider(int pos, int width, int *value, int min, int max, int style, int unused);
int  AddStatusField(int pos, int width, GuiTextProc proc, void *data);
int  AddTextBox(int pos, const char *text, int width, int lines, int style);
void MakeStretchable(int id, GuiProc proc, void *data, int style);

void AddHandler(int id, GuiProc proc, void *data);
void GetEditData(int *scan, int *ascii, int *offset);
void Refresh(int id);
void Activate(int id);
void DeActivate(int id);

#endif
