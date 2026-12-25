/*
    OpenGL port of the Vertigo flight simulator.
    A small dialog toolkit with the interface of CGUI, for the menus.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"
#include "cgui.h"

#include <ctype.h>

#define DIALOG_PAD   10
#define BORDER_PAD   7
#define ROW_GAP      (TOUCH ? 6 : 4)
#define COLUMN_GAP   (TOUCH ? 12 : 8)
#define EMPTY_TAG_H  (TOUCH ? 2 : 4)
#define BOX_SIZE     (TOUCH ? 15 : 11) /* Check boxes and radio buttons */
#define SCROLLBAR_W  (TOUCH ? 20 : 12)
#define SPIN_W       11
#define SLIDER_KNOB  (TOUCH ? 15 : 7)
#define SLIDER_H     (TOUCH ? 17 : 10) /* The knob, without the scale below it */
#define FINGER_ROOM  (TOUCH ? 7 : 0)   /* Added to the height of what can be pressed */
#define EDGE_GAP     8                 /* Between a dialog and the edges of the window, both together */
#define MIN_LINES    8
#define MAX_MENUS    8
#define MAX_ITEMS    16
#define MAX_EVENTS   16
#define EDIT_SIZE    16
#define BACKGROUND_BRIGHTNESS 0.45f

typedef enum {
  CONTAINER, TAG, BUTTON, CHECK, RADIO, DROPDOWN, EDIT, SLIDER, STATUS, TEXTBOX
} WidgetType;

typedef struct Widget {
  struct Widget *parent, *first, *last, *next;
  int         id, pos;
  WidgetType  type;
  int         disabled;
  int         x, y, w, h;              /* Relative to the parent during layout, then absolute */
  char       *text;
  const FONT *font;

  GuiProc     proc, handler;
  GuiTextProc text_proc;
  void       *data, *handler_data;

  int        *value;                   /* Check, radio, dropdown, slider, integer edit box */
  float      *float_value;
  int         index;                   /* Of a radio button in its group */
  int         min, max, step;
  int         width, style;
  const char **choices;
  int         nchoices;

  char        edit[EDIT_SIZE];
  char       *file;                    /* Contents of a text box */
  char      **lines;
  int         nlines, max_lines, visible, scroll;
} Widget;

typedef struct Menu {
  char    text[40];
  GuiProc open;
  void   *data;
  int     x, w;
} Menu;

typedef struct Dialog {
  struct Dialog *below;
  char           title[64];
  Widget        *root, *current;       /* Current: where new widgets go */
  Widget        *focus;
  Menu           menus[MAX_MENUS];
  int            nmenus;
  int            shown;
  int            x, y, w, h;
  int            scroll;               /* When it is higher than the window */
} Dialog;

typedef struct Item {
  char    text[64];
  int     disabled;
  GuiProc proc;
  void   *data;
} Item;

typedef struct Event {
  GuiProc      proc;
  void        *data;
  unsigned int due;
} Event;

static BITMAP     *canvas;
static float       canvas_scale;
static int         room_w, room_h;     /* For a dialog on the canvas */
static const FONT *current_font;
static Dialog     *top;
static int         next_id = 1;
static int         running;
static Event       events[MAX_EVENTS];
static int         nevents;

/* The open menu or dropdown list */
static Item    items[MAX_ITEMS];
static int     nitems, item_selected;
static int     popup_open, popup_x, popup_y, popup_w;
static int     popup_menu;             /* Index of the menu, or -1 for a dropdown list */
static Widget *popup_owner;

static Widget *pressed;                /* Holds the mouse */
static int     mouse_cx, mouse_cy;
static int     edit_fresh;             /* The next character replaces the old text */
static int     edit_dirty;
static int     edit_scan, edit_ascii;

static int col_face, col_light, col_shadow, col_dark, col_text, col_disabled;
static int col_title, col_title_off, col_field, col_select, col_select_text;

/* ---------- Text helpers ---------- */

/* '~' marks the hotkey and is not shown */
static int label_length(const FONT *f, const char *text)
{
  return text_length(f, text) - (strchr(text, '~') ? text_length(f, "~") : 0);
}

static int label_hotkey(const char *text)
{
  const char *mark = text ? strchr(text, '~') : NULL;
  return mark ? tolower((unsigned char)mark[1]) : 0;
}

static void draw_label(const FONT *f, const char *text, int x, int y, int color)
{
  const char *mark = strchr(text, '~');
  char        part[256];

  if (!mark) {
    textout(canvas, f, text, (float)x, (float)y, color);
    return;
  }
  snprintf(part, sizeof(part), "%.*s", (int)(mark - text), text);
  textout(canvas, f, part, (float)x, (float)y, color);
  x += text_length(f, part);
  snprintf(part, sizeof(part), "%c", mark[1]);
  rectfill(canvas, (float)x, (float)y + text_height(f), (float)x + text_length(f, part) - 1,
           (float)y + text_height(f) + 1, color);
  textout(canvas, f, mark + 1, (float)x, (float)y, color);
}

static void box(int x, int y, int w, int h, int color)
{
  rectfill(canvas, (float)x, (float)y, (float)x + w, (float)y + h, color);
}

static void bevel(int x, int y, int w, int h, int fill, int raised)
{
  int upper = raised ? col_light : col_shadow;
  int lower = raised ? col_shadow : col_light;
  box(x, y, w, h, fill);
  box(x, y, w, 1, upper);
  box(x, y, 1, h, upper);
  box(x, y + h - 1, w, 1, lower);
  box(x + w - 1, y, 1, h, lower);
}

static void triangle_mark(int x, int y, int size, int down, int color)
{
  int i;
  for (i = 0; i < size; i++) {
    int width = 2 * (down ? size - i : i + 1) - 1;
    box(x - width / 2, y + i, width, 1, color);
  }
}

/* ---------- Widgets ---------- */

static Widget *find_widget_in(Widget *w, int id)
{
  Widget *child, *found;

  if (w->id == id) return w;
  for (child = w->first; child; child = child->next)
    if ((found = find_widget_in(child, id))) return found;
  return NULL;
}

static Widget *find_widget(int id)
{
  Dialog *d;
  Widget *found;

  for (d = top; d; d = d->below)
    if ((found = find_widget_in(d->root, id))) return found;
  return NULL;
}

static void free_widget(Widget *w)
{
  Widget *child = w->first, *next;

  for (; child; child = next) {
    next = child->next;
    free_widget(child);
  }
  free(w->text);
  free(w->file);
  free(w->lines);
  free(w);
}

static Widget *new_widget(WidgetType type, int pos, const char *text)
{
  Widget *w = calloc(1, sizeof(Widget));

  if (!w) exit(1);
  w->id   = next_id++;
  w->type = type;
  w->pos  = pos;
  w->font = current_font;
  w->text = strdup(text ? text : "");
  return w;
}

static Widget *add_widget(WidgetType type, int pos, const char *text)
{
  Widget *w = new_widget(type, pos, text);
  Widget *parent = top->current;

  w->parent = parent;
  if (parent->last) parent->last->next = w;
  else              parent->first = w;
  parent->last = w;
  return w;
}

static void format_edit(Widget *w)
{
  if (w->float_value) snprintf(w->edit, sizeof(w->edit), "%g", *w->float_value);
  else                snprintf(w->edit, sizeof(w->edit), "%d", *w->value);
}

static void refresh_widget(Widget *w)
{
  Widget *child;

  if (w->type == STATUS) {
    char text[256] = "";
    w->text_proc(w->data, text);
    free(w->text);
    w->text = strdup(text);
  }
  if (w->type == EDIT) format_edit(w);
  for (child = w->first; child; child = child->next) refresh_widget(child);
}

/* ---------- Interface: setup ---------- */

int InitCgui(int w, int h, int depth)
{
  (void)w; (void)h; (void)depth;

  canvas       = create_bitmap(1, 1);
  if (!canvas) return 0;
  canvas->is_page = 0;
  current_font = font;
  nevents      = 0;
  popup_open   = 0;
  pressed      = NULL;
  set_gui_input(1);

  col_face        = makecol(200, 202, 206);
  col_light       = makecol(245, 246, 248);
  col_shadow      = makecol(128, 131, 138);
  col_dark        = makecol(60, 63, 70);
  col_text        = makecol(16, 18, 24);
  col_disabled    = makecol(148, 150, 156);
  col_title       = makecol(24, 62, 128);
  col_title_off   = makecol(110, 118, 134);
  col_field       = makecol(252, 252, 252);
  col_select      = makecol(40, 88, 170);
  col_select_text = makecol(255, 255, 255);
  return 1;
}

void DeInitCgui(void)
{
  while (top) CloseWin(NULL);
  destroy_bitmap(canvas);
  canvas = NULL;
  set_gui_input(0);
}

void SetCguiColors(int scheme)
{
  (void)scheme;
}

FONT *GetCguiFont(void)
{
  return (FONT *)current_font;
}

void SetCguiFont(FONT *f)
{
  current_font = f;
}

/* ---------- Interface: dialogs ---------- */

int MkDialogue(int size, const char *title, int attributes)
{
  Dialog *d = calloc(1, sizeof(Dialog));

  (void)size;
  (void)attributes;
  if (!d) exit(1);
  snprintf(d->title, sizeof(d->title), "%s", title);
  d->root    = new_widget(CONTAINER, DOWNLEFT, "");
  d->current = d->root;
  d->below   = top;
  top        = d;
  pressed    = NULL;
  popup_open = 0;
  return d->root->id;
}

static void layout_all(void);
static void fold_dialog(Dialog *d);

void DisplayWin(void)
{
  refresh_widget(top->root);
  if (TOUCH) fold_dialog(top);
  top->shown = 1;
}

void CloseWin(void *unused)
{
  Dialog *d = top;

  (void)unused;
  if (!d) return;
  top        = d->below;
  pressed    = NULL;
  popup_open = 0;
  edit_dirty = 0;
  free_widget(d->root);
  free(d);
}

void StopProcessEvents(void)
{
  running = 0;
}

void GenEvent(GuiProc proc, void *data, int msec, int unused)
{
  (void)unused;
  if (nevents == MAX_EVENTS) return;
  events[nevents].proc = proc;
  events[nevents].data = data;
  events[nevents].due  = sys_msec() + msec;
  nevents++;
}

/* ---------- Interface: menus ---------- */

void MakeMenuBar(void)
{
}

void EndMenu(void)
{
}

void MkMenuBarItem(const char *text, GuiProc open, void *data)
{
  Menu *m;

  if (top->nmenus == MAX_MENUS) return;
  m = top->menus + top->nmenus++;
  snprintf(m->text, sizeof(m->text), "%s", text);
  m->open = open;
  m->data = data;
}

void MkMenuItem(int disabled, const char *text, const char *hint, GuiProc proc, void *data)
{
  Item *item;

  (void)hint;
  if (nitems == MAX_ITEMS) return;
  item = items + nitems++;
  snprintf(item->text, sizeof(item->text), "%s", text);
  item->disabled = disabled;
  item->proc     = proc;
  item->data     = data;
}

/* ---------- Interface: objects ---------- */

int StartContainer(int pos, int size, const char *title, int type)
{
  Widget *w = add_widget(CONTAINER, pos, title);
  (void)size;
  w->style     = type;
  top->current = w;
  return w->id;
}

void EndContainer(void)
{
  if (top->current->parent) top->current = top->current->parent;
}

int AddTag(int pos, const char *text)
{
  return add_widget(TAG, pos, text)->id;
}

int AddButton(int pos, const char *text, GuiProc proc, void *data)
{
  Widget *w = add_widget(BUTTON, pos, text);
  w->proc = proc;
  w->data = data;
  return w->id;
}

int AddCheck(int pos, const char *text, int *value)
{
  Widget *w = add_widget(CHECK, pos, text);
  w->value = value;
  return w->id;
}

int MkRadioContainer(int pos, int *value, int direction)
{
  Widget *w = add_widget(CONTAINER, pos, "");
  w->value     = value;
  w->style     = 0;
  w->step      = direction;
  top->current = w;
  return w->id;
}

int AddRadioButton(const char *text)
{
  Widget *group = top->current, *w;

  w = add_widget(RADIO, group->step == R_HORIZONTAL && group->first ? RIGHT : DOWNLEFT, text);
  w->value = group->value;
  w->index = group->max++;
  return w->id;
}

void EndRadioContainer(void)
{
  EndContainer();
}

int AddDropDownS(int pos, int width, const char *text, int *value, const char **choices, int n)
{
  Widget *w = add_widget(DROPDOWN, pos, text);
  (void)width;
  w->value    = value;
  w->choices  = choices;
  w->nchoices = n;
  return w->id;
}

void HookSpinButtons(int id, int *value, int step, int big_step, int min, int max)
{
  Widget *w = find_widget(id);
  (void)value;
  (void)big_step;
  if (!w || TOUCH) return;             /* Too small for a finger. The list does the same. */
  w->step = step;
  w->min  = min;
  w->max  = max;
}

int AddEditBox(int pos, int width, const char *text, int type, int unused, void *value)
{
  Widget *w = add_widget(EDIT, pos, text);
  (void)unused;
  w->width = width;
  if (type == FFLOAT) w->float_value = value;
  else                w->value       = value;
  return w->id;
}

int AddSlider(int pos, int width, int *value, int min, int max, int style, int unused)
{
  Widget *w = add_widget(SLIDER, pos, "");
  (void)unused;
  w->width = width;
  w->value = value;
  w->min   = min;
  w->max   = max;
  w->style = style;
  return w->id;
}

int AddStatusField(int pos, int width, GuiTextProc proc, void *data)
{
  Widget *w = add_widget(STATUS, pos, "");
  w->width     = width;
  w->text_proc = proc;
  w->data      = data;
  return w->id;
}

/* Read a text file and expand the tabs */
static char *read_text_file(const char *name)
{
  FILE *fp = fopen(name, "rb");
  char *text;
  size_t size = 0, capacity = 65536;
  int   c, column = 0;

  if (!fp) return NULL;
  text = malloc(capacity);
  while (text && (c = getc(fp)) != EOF) {
    int n = 1;

    if (c == '\r' || c == 26) continue;
    if (size + 16 > capacity) {
      char *grown = realloc(text, capacity *= 2);
      if (!grown) break;
      text = grown;
    }
    if (c == '\t') {
      n = 8 - column % 8;
      c = ' ';
    }
    column = c == '\n' ? 0 : column + n;
    while (n--) text[size++] = (char)c;
  }
  fclose(fp);
  if (text) text[size] = 0;
  return text;
}

int AddTextBox(int pos, const char *text, int width, int lines, int style)
{
  Widget *w = add_widget(TEXTBOX, pos, "");
  char   *p;
  int     n = 1;

  w->width     = width;
  w->style     = style;
  w->max_lines = lines;
  w->file      = style & TB_TEXTFILE ? read_text_file(text) : strdup(text);
  if (!w->file) {
    char message[300];
    snprintf(message, sizeof(message), "Cannot read %s", text);
    w->file = strdup(message);
  }
  for (p = w->file; *p; p++)
    if (*p == '\n') n++;
  w->lines = calloc(n, sizeof(char *));
  if (!w->lines) exit(1);
  p = w->file;
  while (w->nlines < n) {
    char *end = strchr(p, '\n');
    w->lines[w->nlines++] = p;
    if (!end) break;
    *end = 0;
    p = end + 1;
  }
  if (!w->max_lines) w->max_lines = w->nlines;
  return w->id;
}

void MakeStretchable(int id, GuiProc proc, void *data, int style)
{
  (void)id; (void)proc; (void)data; (void)style;     /* Text boxes always fit the window */
}

void AddHandler(int id, GuiProc proc, void *data)
{
  Widget *w = find_widget(id);
  if (!w) return;
  w->handler      = proc;
  w->handler_data = data;
}

void GetEditData(int *scan, int *ascii, int *offset)
{
  *scan   = edit_scan;
  *ascii  = edit_ascii;
  *offset = 0;
}

void Refresh(int id)
{
  Widget *w = find_widget(id);
  if (w) refresh_widget(w);
}

void Activate(int id)
{
  Widget *w = find_widget(id);
  if (w) w->disabled = 0;
}

void DeActivate(int id)
{
  Widget *w = find_widget(id);
  if (w) w->disabled = 1;
}

/* ---------- Layout ---------- */

static int choices_width(const Widget *w)
{
  int i, width = 0;
  for (i = 0; i < w->nchoices; i++) {
    int n = text_length(w->font, w->choices[i]);
    if (n > width) width = n;
  }
  return width;
}

static int line_height(const Widget *w)
{
  return text_height(w->font) + 2;
}

/* Everything except containers has a size of its own */
static void measure(Widget *w)
{
  int th = text_height(w->font);

  switch (w->type) {
  case CONTAINER:
    break;
  case TAG:
    w->w = text_length(w->font, w->text);
    w->h = *w->text ? th + 2 : EMPTY_TAG_H;
    break;
  case BUTTON:
    w->w = label_length(w->font, w->text) + 20;
    w->h = th + 9 + FINGER_ROOM;
    if (w->w < 60) w->w = 60;
    break;
  case CHECK:
  case RADIO:
    w->w = BOX_SIZE + 6 + label_length(w->font, w->text);
    w->h = BOX_SIZE + 2 + FINGER_ROOM / 2;
    break;
  case DROPDOWN:
    w->w = label_length(w->font, w->text) + choices_width(w) + 8 + SCROLLBAR_W
         + (w->step ? SPIN_W + 2 : 0);
    w->h = th + 7 + FINGER_ROOM;
    break;
  case EDIT:
    w->w = label_length(w->font, w->text) + 5 + w->width + 14;
    w->h = th + 6 + FINGER_ROOM;
    break;
  case SLIDER:
    w->w = w->width + SLIDER_KNOB + (w->style & SL_LABEL ? 32 : 0);
    w->h = SLIDER_H + 3;
    break;
  case STATUS:
    w->w = text_length(w->font, w->text) + 8;
    if (w->w < w->width) w->w = w->width;
    w->h = th + 6;
    break;
  case TEXTBOX:
    w->w = w->width;
    if (w->visible <= 0) w->visible = w->max_lines;
    w->h = w->visible * line_height(w) + 6;
    break;
  }
}

static int container_top(const Widget *w)
{
  if (!(w->style & CT_BORDER)) return 0;
  return *w->text ? text_height(w->font) + 5 : BORDER_PAD;
}

static int container_pad(const Widget *w)
{
  return w->style & CT_BORDER ? BORDER_PAD : 0;
}

/* Place the children in rows. The size of the container follows from them. */
static void layout(Widget *c)
{
  int     pad = container_pad(c);
  int     y = container_top(c), width = 0;
  Widget *row = c->first, *w, *end;

  while (row) {
    int x = pad, height = 0;

    for (w = row; w && (w == row || (w->pos & RIGHT)); w = w->next) {
      if (w->type == CONTAINER) layout(w);
      else                      measure(w);
      w->x = x;
      x   += w->w + COLUMN_GAP;
      if (w->h > height) height = w->h;
    }
    end = w;
    if (x - COLUMN_GAP + pad > width) width = x - COLUMN_GAP + pad;
    for (w = row; w != end; w = w->next) {
      if (w->type == CONTAINER) {
        w->y = y;
        w->h = height;
      }
      else w->y = y + (height - w->h) / 2;
    }
    y  += height + (end ? ROW_GAP : 0);
    row = end;
  }
  if ((c->style & CT_BORDER) && *c->text) {
    int needed = text_length(c->font, c->text) + 20;
    if (needed > width) width = needed;
  }
  c->w = width;
  c->h = y + pad;
}

/* Turn relative positions into absolute, and use up the spare width */
static void arrange(Widget *c)
{
  Widget *w;

  for (w = c->first; w; w = w->next) {
    int last_in_row = !w->next || (w->next->pos & DOWNLEFT);
    int spare       = c->w - container_pad(c) - (w->x + w->w);

    if (last_in_row && spare > 0) {
      if (w->type == CONTAINER && (w->style & CT_BORDER)) w->w += spare;
      if (w->pos & ALIGNRIGHT)                            w->x += spare;
    }
    w->x += c->x;
    w->y += c->y;
    if (w->type == CONTAINER) arrange(w);
  }
}

static Widget *find_type(Widget *w, WidgetType type)
{
  Widget *child, *found;

  if (w->type == type) return w;
  for (child = w->first; child; child = child->next)
    if ((found = find_type(child, type))) return found;
  return NULL;
}

static int title_height(const Dialog *d)
{
  return text_height(d->root->font) + 8;
}

static int menubar_height(const Dialog *d)
{
  return d->nmenus ? text_height(d->root->font) + 7 + FINGER_ROOM : 0;
}

static void layout_dialog(Dialog *d)
{
  Widget *root = d->root;
  Widget *text = find_type(root, TEXTBOX);
  int     i, x, above;

  layout(root);
  above = title_height(d) + menubar_height(d) + DIALOG_PAD;

  if (text && (text->style & TB_TEXTFILE)) {
    /* Show as many lines as there is room for */
    int room  = room_h - (above + root->h + DIALOG_PAD - text->h) - 6;
    int lines = room / line_height(text);
    if (lines > text->max_lines) lines = text->max_lines;
    if (lines < MIN_LINES)       lines = MIN_LINES;
    if (lines != text->visible) {
      text->visible = lines;
      layout(root);
    }
  }

  x = 4;
  for (i = 0; i < d->nmenus; i++) {
    d->menus[i].x = x;
    d->menus[i].w = label_length(root->font, d->menus[i].text) + 8 + FINGER_ROOM;
    x += d->menus[i].w;
  }
  i = text_length(root->font, d->title) + 16;
  if (x + 4 - 2 * DIALOG_PAD > root->w) root->w = x + 4 - 2 * DIALOG_PAD;
  if (i - 2 * DIALOG_PAD > root->w)     root->w = i - 2 * DIALOG_PAD;

  d->w = root->w + 2 * DIALOG_PAD;
  d->h = above + root->h + DIALOG_PAD;
  d->x = (canvas->w - d->w) / 2;
  d->y = (canvas->h - d->h) / 2;
  if (d->scroll > d->h - room_h) d->scroll = d->h - room_h;
  if (d->scroll < 0)             d->scroll = 0;
  if (TOUCH && d->h > room_h) d->y = (canvas->h - room_h) / 2 - d->scroll;
  root->x = d->x + DIALOG_PAD;
  root->y = d->y + above;
  arrange(root);
}

#ifdef TOUCH_CONTROLS

#define DP_PER_UNIT     1.5f           /* Letters of 2 mm, buttons of 6 mm */
#define MAX_DP_PER_UNIT 2.2f
#define MIN_ROOM_H      230
#define SMALLEST        0.75f          /* Rather a little smaller than to be scrolled */

static void layout_top(int w, int h, float scale)
{
  int left, upper, right, lower;

  sys_safe_area(&left, &upper, &right, &lower);
  canvas_scale = scale;
  canvas->w    = (int)(w / scale);
  canvas->h    = (int)(h / scale);
  room_w       = canvas->w - EDGE_GAP - 2 * (int)((left > right ? left : right) / scale);
  room_h       = canvas->h - EDGE_GAP - 2 * (int)((upper > lower ? upper : lower) / scale);
  if (room_w < 1) room_w = 1;                          /* Half of the screen can be another app */
  if (room_h < 1) room_h = 1;
  layout_dialog(top);
}

/* The size of a finger decides here, and not the size of the screen. Only one
   dialog is visible at a time, so that each can be as large as possible. */
static void layout_all(void)
{
  int   w, h;
  float scale, fit;

  sys_window_size(&w, &h);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  scale = sys_pixels_per_dp() * DP_PER_UNIT;
  if (h / scale < MIN_ROOM_H) scale = (float)h / MIN_ROOM_H;
  layout_top(w, h, scale);

  fit = (float)room_w / top->w;
  if (fit > (float)room_h / top->h) fit = (float)room_h / top->h;
  if (fit < SMALLEST) {
    /* It can be scrolled up and down, but has to fit from side to side */
    fit = (float)room_w / top->w;
    if (fit > 1) fit = 1;
  }
  else if (fit > MAX_DP_PER_UNIT / DP_PER_UNIT) fit = MAX_DP_PER_UNIT / DP_PER_UNIT;
  if (fit != 1) layout_top(w, h, scale * fit * 0.99f);
}

/* A phone has room beside a long dialog, but not below it. So its second half
   goes to the right of the first. */
static void fold_dialog(Dialog *d)
{
  Widget *root = d->root, *row, *before = NULL, *split = NULL, *last_above = NULL;
  Widget *column[2], *w, *text = find_type(root, TEXTBOX);
  int     i, half, best, width[2] = {0, 0};

  layout_all();
  if (d->h <= room_h || (text && (text->style & TB_TEXTFILE))) return;

  layout(root);                                          /* Without using up the spare width */
  best = root->h;
  for (row = root->first; row; before = row, row = row->next) {
    if (!before || (row->pos & RIGHT)) continue;
    half = row->y;
    if (half < root->h - half) half = root->h - half;    /* The higher one */
    if (half < best) {
      best       = half;
      split      = row;
      last_above = before;
    }
  }
  if (!split) return;

  for (i = 0, w = root->first; w; w = w->next) {
    if (w == split) i = 1;
    if (w->x + w->w > width[i]) width[i] = w->x + w->w;
  }
  if ((width[0] + width[1] + 2 * DIALOG_PAD + COLUMN_GAP) * SMALLEST > room_w) return;

  for (i = 0; i < 2; i++) {
    column[i]         = new_widget(CONTAINER, i ? RIGHT : DOWNLEFT, "");
    column[i]->parent = root;
  }
  column[0]->first = root->first;
  column[0]->last  = last_above;
  column[1]->first = split;
  column[1]->last  = root->last;
  last_above->next = NULL;
  for (i = 0; i < 2; i++)
    for (w = column[i]->first; w; w = w->next) w->parent = column[i];
  root->first     = column[0];
  column[0]->next = column[1];
  root->last      = column[1];
}

#else

static void fold_dialog(Dialog *d)
{
  (void)d;
}

/* Large pixels on a large window, but every dialog has to fit */
static void layout_all(void)
{
  Dialog *d;
  int     w, h, pass;

  sys_window_size(&w, &h);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  canvas_scale = (float)(w / 700 < h / 480 ? w / 700 : h / 480);
  if (canvas_scale < 1) canvas_scale = 1;

  for (pass = 0; pass < 2; pass++) {
    float fit = 1;

    canvas->w = (int)(w / canvas_scale);
    canvas->h = (int)(h / canvas_scale);
    room_w    = canvas->w - EDGE_GAP;
    room_h    = canvas->h - EDGE_GAP;
    for (d = top; d; d = d->below) {
      float fx, fy;
      layout_dialog(d);
      fx = canvas->w / (float)(d->w + EDGE_GAP);
      fy = canvas->h / (float)(d->h + EDGE_GAP);
      if (fx < fit) fit = fx;
      if (fy < fit) fit = fy;
    }
    if (fit >= 1) break;
    canvas_scale *= fit;
  }
}

#endif

/* ---------- Drawing ---------- */

static int dropdown_box_x(const Widget *w)
{
  return w->x + label_length(w->font, w->text);
}

static int dropdown_box_w(const Widget *w)
{
  return w->w - label_length(w->font, w->text) - (w->step ? SPIN_W + 2 : 0);
}

static void focus_mark(int x, int y, int w, int h)
{
  box(x, y, w, 1, col_select);
  box(x, y + h - 1, w, 1, col_select);
  box(x, y, 1, h, col_select);
  box(x + w - 1, y, 1, h, col_select);
}

static void draw_widget(const Widget *w, const Dialog *d)
{
  int  th     = text_height(w->font);
  int  color  = w->disabled ? col_disabled : col_text;
  int  focus  = d == top && d->focus == w;
  int  center = w->y + (w->h - th) / 2;
  int  box_y  = w->y + (w->h - BOX_SIZE) / 2;
  char text[32];
  int  i;
  const Widget *child;

  switch (w->type) {
  case CONTAINER:
    if (w->style & CT_BORDER) {
      int y = *w->text ? w->y + th / 2 : w->y;
      int h = w->y + w->h - y;
      box(w->x + 1, y + 1, w->w - 1, 1, col_light);
      box(w->x + 1, y + 1, 1, h - 1, col_light);
      box(w->x + 1, y + h - 1, w->w - 1, 1, col_light);
      box(w->x + w->w - 1, y + 1, 1, h - 1, col_light);
      box(w->x, y, w->w - 1, 1, col_shadow);
      box(w->x, y, 1, h - 1, col_shadow);
      box(w->x, y + h - 2, w->w - 1, 1, col_shadow);
      box(w->x + w->w - 2, y, 1, h - 1, col_shadow);
      if (*w->text) {
        box(w->x + 7, w->y, text_length(w->font, w->text) + 6, th + 1, col_face);
        draw_label(w->font, w->text, w->x + 10, w->y, color);
      }
    }
    for (child = w->first; child; child = child->next) draw_widget(child, d);
    break;

  case TAG:
    draw_label(w->font, w->text, w->x, w->y + 1, color);
    break;

  case BUTTON: {
    int down = pressed == w && mouse_cx >= w->x && mouse_cx < w->x + w->w
                            && mouse_cy >= w->y && mouse_cy < w->y + w->h;
    bevel(w->x, w->y, w->w, w->h, col_face, !down);
    if (focus) focus_mark(w->x + 2, w->y + 2, w->w - 4, w->h - 4);
    draw_label(w->font, w->text, w->x + (w->w - label_length(w->font, w->text)) / 2 + down,
               center + down, color);
    break;
  }

  case CHECK:
    bevel(w->x, box_y, BOX_SIZE, BOX_SIZE, w->disabled ? col_face : col_field, 0);
    if (*w->value) {
      float s = BOX_SIZE / 11.0f, x = (float)w->x, y = (float)box_y;
      line(canvas, x + 3.0f * s, y + 5.5f * s, x + 5.0f * s, y + 8.0f * s, color);
      line(canvas, x + 5.0f * s, y + 8.0f * s, x + 8.5f * s, y + 3.0f * s, color);
    }
    draw_label(w->font, w->text, w->x + BOX_SIZE + 6, center, color);
    if (focus) focus_mark(w->x + BOX_SIZE + 3, w->y, w->w - BOX_SIZE - 1, w->h);
    break;

  case RADIO: {
    float cx = w->x + BOX_SIZE / 2.0f, cy = box_y + BOX_SIZE / 2.0f;
    circlefill(canvas, cx, cy, BOX_SIZE / 2.0f, col_shadow);
    circlefill(canvas, cx, cy, BOX_SIZE / 2.0f - 1, w->disabled ? col_face : col_field);
    if (*w->value == w->index) circlefill(canvas, cx, cy, BOX_SIZE / 4.4f, color);
    draw_label(w->font, w->text, w->x + BOX_SIZE + 6, center, color);
    if (focus) focus_mark(w->x + BOX_SIZE + 3, w->y, w->w - BOX_SIZE - 1, w->h);
    break;
  }

  case DROPDOWN: {
    int bx = dropdown_box_x(w), bw = dropdown_box_w(w);
    draw_label(w->font, w->text, w->x, center, color);
    bevel(bx, w->y, bw, w->h, col_field, 0);
    if (focus) focus_mark(bx, w->y, bw, w->h);
    if (*w->value >= 0 && *w->value < w->nchoices)
      textout(canvas, w->font, w->choices[*w->value], bx + 4.0f, (float)center, color);
    bevel(bx + bw - SCROLLBAR_W - 1, w->y + 1, SCROLLBAR_W, w->h - 2, col_face, 1);
    triangle_mark(bx + bw - SCROLLBAR_W / 2 - 1, w->y + w->h / 2 - 2, 4, 1, color);
    if (w->step) {
      int sx = w->x + w->w - SPIN_W, half = w->h / 2;
      bevel(sx, w->y, SPIN_W, half, col_face, 1);
      bevel(sx, w->y + half, SPIN_W, w->h - half, col_face, 1);
      triangle_mark(sx + SPIN_W / 2, w->y + half / 2 - 1, 3, 0, color);
      triangle_mark(sx + SPIN_W / 2, w->y + half + (w->h - half) / 2 - 1, 3, 1, color);
    }
    break;
  }

  case EDIT: {
    int bx = w->x + label_length(w->font, w->text) + 5;
    int bw = w->x + w->w - bx;
    int length = text_length(w->font, w->edit);
    draw_label(w->font, w->text, w->x, center, color);
    bevel(bx, w->y, bw, w->h, col_field, 0);
    if (focus) {
      focus_mark(bx, w->y, bw, w->h);
      if (edit_fresh) box(bx + 4, center - 1, length, th + 2, col_select);
      else if (sys_msec() / 500 % 2) box(bx + 4 + length, center - 1, 1, th + 2, col_text);
    }
    textout(canvas, w->font, w->edit, bx + 4.0f, (float)center,
            focus && edit_fresh ? col_select_text : color);
    break;
  }

  case SLIDER: {
    int range = w->max - w->min;
    int knob  = w->x + (range ? (*w->value - w->min) * w->width / range : 0);
    if (w->style & SL_SCALE)
      for (i = 0; i <= 4; i++)
        box(w->x + SLIDER_KNOB / 2 + w->width * i / 4, w->y + SLIDER_H, 1, 3, col_shadow);
    bevel(w->x, w->y + SLIDER_H / 2 - 2, w->width + SLIDER_KNOB, 4, col_shadow, 0);
    bevel(knob, w->y, SLIDER_KNOB, SLIDER_H, w->disabled ? col_face : focus ? col_select : col_light, 1);
    box(knob, w->y, 1, SLIDER_H, col_shadow);
    box(knob, w->y, SLIDER_KNOB, 1, col_shadow);
    if (w->style & SL_LABEL) {
      snprintf(text, sizeof(text), "%d", *w->value);
      textout(canvas, w->font, text, w->x + w->width + SLIDER_KNOB + 6.0f,
              w->y + SLIDER_H / 2 - 3.0f, color);
    }
    break;
  }

  case STATUS:
    bevel(w->x, w->y, w->w, w->h, col_face, 0);
    textout(canvas, w->font, w->text, w->x + 4.0f, (float)center, color);
    break;

  case TEXTBOX: {
    int margin = 4 + (w->style & 0xFF);
    bevel(w->x, w->y, w->w, w->h, w->style & TB_FRAMESINK ? col_field : col_face,
          !(w->style & TB_FRAMESINK));
    for (i = 0; i < w->visible && w->scroll + i < w->nlines; i++)
      textout(canvas, w->font, w->lines[w->scroll + i], (float)w->x + margin,
              (float)w->y + 4 + i * line_height(w), color);
    if (w->nlines > w->visible) {
      int track = w->h - 2;
      int knob  = track * w->visible / w->nlines;
      if (knob < 12) knob = 12;
      box(w->x + w->w - SCROLLBAR_W - 1, w->y + 1, SCROLLBAR_W, track, col_light);
      bevel(w->x + w->w - SCROLLBAR_W - 1,
            w->y + 1 + (track - knob) * w->scroll / (w->nlines - w->visible),
            SCROLLBAR_W, knob, col_face, 1);
    }
    break;
  }
  }
}

static int popup_item_height(void)
{
  int h = text_height(top->root->font) + 5 + 9 * TOUCH;

  /* The longest list has to fit too */
  if (TOUCH && nitems && nitems * h > room_h) h = room_h / nitems;
  return h;
}

static void draw_popup(void)
{
  const FONT *f = top->root->font;
  int i, h = popup_item_height();

  box(popup_x + 3, popup_y + 3, popup_w, nitems * h + 4, col_dark);
  bevel(popup_x, popup_y, popup_w, nitems * h + 4, popup_menu >= 0 ? col_face : col_field, 1);
  for (i = 0; i < nitems; i++) {
    int selected = i == item_selected;
    if (selected) box(popup_x + 2, popup_y + 2 + i * h, popup_w - 4, h, col_select);
    draw_label(f, items[i].text, popup_x + 6, popup_y + 2 + i * h + (h - text_height(f)) / 2,
               items[i].disabled ? col_disabled : selected ? col_select_text : col_text);
  }
}

static void draw_dialog(const Dialog *d)
{
  const FONT *f = d->root->font;
  int i, active = d == top;

  box(d->x + 4, d->y + 4, d->w, d->h, makecol(12, 14, 20));
  bevel(d->x, d->y, d->w, d->h, col_face, 1);
  box(d->x + 2, d->y + 2, d->w - 4, title_height(d) - 3, active ? col_title : col_title_off);
  textout(canvas, f, d->title, d->x + 7.0f, d->y + 5.0f, col_select_text);

  if (d->nmenus) {
    int y = d->y + title_height(d), h = menubar_height(d);
    box(d->x + 1, y + h - 1, d->w - 2, 1, col_shadow);
    for (i = 0; i < d->nmenus; i++) {
      int open = active && popup_open && popup_menu == i;
      if (open) box(d->x + d->menus[i].x, y, d->menus[i].w, h - 1, col_select);
      draw_label(f, d->menus[i].text, d->x + d->menus[i].x + 4 + FINGER_ROOM / 2,
                 y + (h - 1 - text_height(f)) / 2, open ? col_select_text : col_text);
    }
  }
  draw_widget(d->root, d);

  if (TOUCH && d->h > room_h) {                      /* Shows that there is more, and where one is */
    int track = canvas->h - 4, bar = track * room_h / d->h;
    int x     = d->x + d->w + 3;
    box(x, 2, 4, track, col_shadow);
    box(x, 2 + (track - bar) * d->scroll / (d->h - room_h), 4, bar, col_light);
  }
}

static void draw_dialogs_from(const Dialog *d)
{
  if (!d) return;
  if (!TOUCH) draw_dialogs_from(d->below);
  if (d->shown) draw_dialog(d);
}

/* ---------- Number pad ---------- */

/* Stands in for the keyboard on a phone. The one of the system would cover the
   whole dialog, as there is not much height when the phone is held sideways. */
#define PAD_COLUMNS 3
#define PAD_ROWS    5
#define PAD_KEY_W   32
#define PAD_KEY_H   26
#define PAD_W       (PAD_COLUMNS * (PAD_KEY_W + 3) + 7)
#define PAD_H       (PAD_ROWS * (PAD_KEY_H + 3) + 7)

static const struct { const char *label; int scan, ascii; } pad_keys[PAD_COLUMNS * PAD_ROWS - 1] = {
  {"7", KEY_7, '7'},             {"8", KEY_8, '8'}, {"9", KEY_9, '9'},
  {"4", KEY_4, '4'},             {"5", KEY_5, '5'}, {"6", KEY_6, '6'},
  {"1", KEY_1, '1'},             {"2", KEY_2, '2'}, {"3", KEY_3, '3'},
  {"-", KEY_MINUS, '-'},         {"0", KEY_0, '0'}, {".", KEY_STOP, '.'},
  {"<-", KEY_BACKSPACE, '\b'},   {"OK", KEY_ENTER, '\r'}             /* This one is twice as wide */
};
#define PAD_KEYS ((int)(sizeof(pad_keys) / sizeof(pad_keys[0])))

static int pad_is_open(void)
{
  return TOUCH && top && top->focus && top->focus->type == EDIT && !popup_open;
}

/* It is beside the box that is being edited */
static void find_pad(int *x, int *y)
{
  const Widget *w = top->focus;

  *x = w->x + w->w + 8;
  if (*x + PAD_W > canvas->w - 2)    *x = w->x + label_length(w->font, w->text) - 3 - PAD_W;
  if (*x < 2)                        *x = canvas->w - 2 - PAD_W;
  *y = w->y + w->h / 2 - PAD_H / 2;
  if (*y > canvas->h - 2 - PAD_H)    *y = canvas->h - 2 - PAD_H;
  if (*y < 2)                        *y = 2;
}

static void pad_key_box(int key, int *x, int *y, int *w)
{
  *x = 5 + key % PAD_COLUMNS * (PAD_KEY_W + 3);
  *y = 5 + key / PAD_COLUMNS * (PAD_KEY_H + 3);
  *w = key == PAD_KEYS - 1 ? 2 * PAD_KEY_W + 3 : PAD_KEY_W;
}

/* Returns the key, -1 beside all of them, or -2 beside the pad */
static int pad_key_at(int x, int y)
{
  int i, px, py, kx, ky, kw;

  if (!pad_is_open()) return -2;
  find_pad(&px, &py);
  if (x < px || x >= px + PAD_W || y < py || y >= py + PAD_H) return -2;
  for (i = 0; i < PAD_KEYS; i++) {
    pad_key_box(i, &kx, &ky, &kw);
    if (x >= px + kx && x < px + kx + kw && y >= py + ky && y < py + ky + PAD_KEY_H) return i;
  }
  return -1;
}

static void draw_pad(void)
{
  const FONT *f = top->root->font;
  int i, px, py, x, y, w;

  if (!pad_is_open()) return;
  find_pad(&px, &py);
  box(px + 3, py + 3, PAD_W, PAD_H, col_dark);
  bevel(px, py, PAD_W, PAD_H, col_face, 1);
  for (i = 0; i < PAD_KEYS; i++) {
    const char *label = pad_keys[i].label;
    pad_key_box(i, &x, &y, &w);
    bevel(px + x, py + y, w, PAD_KEY_H, col_light, 1);
    textout(canvas, f, label, px + x + (w - text_length(f, label)) / 2.0f,
            py + y + (PAD_KEY_H - text_height(f)) / 2.0f, col_text);
  }
}

static void draw_gui(void)
{
  Layer layers[2] = {{0}};
  int   w, h;

  layout_all();
  reset_bitmap(canvas);
  draw_dialogs_from(top);
  draw_pad();
  if (popup_open) draw_popup();

  layers[0].bmp        = screen;
  layers[0].brightness = BACKGROUND_BRIGHTNESS;
  screen_transform(&layers[0].scale, &layers[0].offset_x, &layers[0].offset_y);
  layers[1].bmp        = canvas;
  layers[1].brightness = 1;
  layers[1].scale      = canvas_scale;
  layers[1].offset_x   = 0;
  layers[1].offset_y   = 0;
  sys_window_size(&w, &h);
  gl_present(layers, 2, w, h);
}

static void repaint_gui(void)
{
  if (top && top->shown) draw_gui();
}

/* ---------- Focus and editing ---------- */

static void call_handler(Widget *w)
{
  if (w->handler) w->handler(w->handler_data);
}

/* The game corrects illegal values when it sees a carriage return */
static void finish_edit(void)
{
  Widget *w = top ? top->focus : NULL;

  if (!w || w->type != EDIT) return;
  if (edit_dirty) {
    edit_dirty = 0;
    edit_scan  = KEY_ENTER;
    edit_ascii = '\r';
    call_handler(w);
  }
  format_edit(w);
  edit_fresh = 1;
}

static void set_focus(Widget *w)
{
  if (top->focus == w) return;
  finish_edit();
  top->focus = w;
  edit_fresh = 1;
  edit_dirty = 0;
}

static void edit_key(Widget *w, int scan, int ascii)
{
  size_t n;

  if (ascii == '\r') {
    edit_dirty = 1;
    finish_edit();
    return;
  }
  if (ascii == '\b') {
    if (edit_fresh) w->edit[0] = 0;
    n = strlen(w->edit);
    if (n) w->edit[n - 1] = 0;
  }
  else if (isdigit(ascii) || ascii == '-' || (ascii == '.' && w->float_value)) {
    if (edit_fresh) w->edit[0] = 0;
    n = strlen(w->edit);
    if (n >= (size_t)(w->width + 10) / 7 || n >= EDIT_SIZE - 1) return;
    w->edit[n]     = (char)ascii;
    w->edit[n + 1] = 0;
  }
  else return;

  edit_fresh = 0;
  edit_dirty = 1;
  if (w->float_value) *w->float_value = (float)atof(w->edit);
  else                *w->value       = atoi(w->edit);
  edit_scan  = scan;
  edit_ascii = ascii;
  call_handler(w);
}

static int focusable(const Widget *w)
{
  return !w->disabled && (w->type == BUTTON || w->type == CHECK || w->type == RADIO ||
                          w->type == DROPDOWN || w->type == EDIT || w->type == SLIDER);
}

static int list_focusable(Widget *w, Widget **list, int n, int max)
{
  Widget *child;
  if (focusable(w) && n < max) list[n++] = w;
  for (child = w->first; child; child = child->next) n = list_focusable(child, list, n, max);
  return n;
}

static void move_focus(int step)
{
  Widget *list[64];
  int     i, n = list_focusable(top->root, list, 0, 64);

  if (!n) return;
  for (i = 0; i < n && list[i] != top->focus; i++) ;
  if (i == n) i = step > 0 ? 0 : n - 1;
  else        i = (i + step + n) % n;
  set_focus(list[i]);
  if (list[i]->y < 10)                               top->scroll -= 10 - list[i]->y;
  if (list[i]->y + list[i]->h > canvas->h - 10)      top->scroll += list[i]->y + list[i]->h - canvas->h + 10;
}

/* ---------- Actions ---------- */

static void open_menu(int index)
{
  Dialog *d = top;
  int     i;

  finish_edit();
  nitems = 0;
  d->menus[index].open(d->menus[index].data);
  popup_open    = 1;
  popup_menu    = index;
  popup_owner   = NULL;
  item_selected = -1;
  popup_x       = d->x + d->menus[index].x;
  popup_y       = d->y + title_height(d) + menubar_height(d) - 1;
  popup_w       = 80;
  for (i = 0; i < nitems; i++) {
    int w = label_length(d->root->font, items[i].text) + 24;
    if (w > popup_w) popup_w = w;
  }
}

static void open_dropdown(Widget *w)
{
  int i, h;

  nitems = 0;
  for (i = 0; i < w->nchoices; i++) MkMenuItem(0, w->choices[i], "", NULL, NULL);
  popup_open    = 1;
  popup_menu    = -1;
  popup_owner   = w;
  item_selected = *w->value;
  popup_x       = dropdown_box_x(w);
  popup_w       = dropdown_box_w(w);
  popup_y       = w->y + w->h;
  h             = nitems * popup_item_height() + 4;
  if (popup_y + h > canvas->h) popup_y = w->y - h > 0 ? w->y - h : canvas->h - h;
  if (popup_y < 0)             popup_y = 0;
}

/* May open or close dialogs, so the caller must not use widgets afterwards */
static void choose_item(int index)
{
  Item item;

  if (index < 0 || index >= nitems || items[index].disabled) return;
  popup_open = 0;
  if (popup_menu >= 0) {
    item = items[index];
    if (item.proc) item.proc(item.data);
  }
  else {
    *popup_owner->value = index;
    call_handler(popup_owner);
  }
}

static void change_value(Widget *w, int value)
{
  int min = w->min, max = w->max;

  if (w->type == DROPDOWN) {
    min = 0;
    max = w->nchoices - 1;
  }
  if (value < min) value = min;
  if (value > max) value = max;
  if (value == *w->value) return;
  *w->value = value;
  call_handler(w);
}

/* May open or close dialogs, so the caller must not use widgets afterwards */
static void activate_widget(Widget *w)
{
  Widget *sibling;

  if (w->disabled) return;
  switch (w->type) {
  case BUTTON:
    finish_edit();
    if (w->proc) w->proc(w->data);
    break;
  case CHECK:
    *w->value = !*w->value;
    call_handler(w);
    break;
  case RADIO:
    if (*w->value == w->index) break;
    *w->value = w->index;
    for (sibling = w->parent->first; sibling; sibling = sibling->next) call_handler(sibling);
    break;
  case DROPDOWN:
    open_dropdown(w);
    break;
  default:
    break;
  }
}

/* ---------- Mouse ---------- */

static Widget *widget_at(Widget *w, int x, int y)
{
  const int slop = TOUCH ? ROW_GAP / 2 : 0;          /* A finger may be a little beside it */
  Widget   *child, *found;

  for (child = w->first; child; child = child->next)
    if ((found = widget_at(child, x, y))) return found;
  if (w->type != CONTAINER && x >= w->x - slop && x < w->x + w->w + slop &&
      y >= w->y - slop && y < w->y + w->h + slop) return w;
  return NULL;
}

static int popup_item_at(int x, int y)
{
  int index = (y - popup_y - 2) / popup_item_height();
  if (x < popup_x || x >= popup_x + popup_w || y < popup_y + 2 || index >= nitems) return -1;
  return index;
}

static int menu_at(int x, int y)
{
  int i, my = top->y + title_height(top);

  if (y < my || y >= my + menubar_height(top)) return -1;
  for (i = 0; i < top->nmenus; i++) {
    int mx = top->x + top->menus[i].x;
    if (x >= mx && x < mx + top->menus[i].w) return i;
  }
  return -1;
}

static void scroll_to(Widget *w, int line)
{
  int max = w->nlines - w->visible;
  if (line > max) line = max;
  if (line < 0)   line = 0;
  w->scroll = line;
}

static void drag(Widget *w, int x, int y)
{
  if (w->type == SLIDER) {
    int range = w->max - w->min;
    int pos   = x - w->x - SLIDER_KNOB / 2;
    if (pos < 0) pos = 0;
    change_value(w, w->min + (pos * range + w->width / 2) / w->width);
  }
  if (w->type == TEXTBOX) {
    int knob = w->h * w->visible / w->nlines;
    int room = w->h - knob;
    if (room > 0) scroll_to(w, (y - w->y - knob / 2) * (w->nlines - w->visible) / room);
  }
}

static void mouse_down(int x, int y)
{
  Widget *w;
  int     menu = menu_at(x, y);
  int     pad  = pad_key_at(x, y);

  if (pad != -2) {
    if (pad >= 0) edit_key(top->focus, pad_keys[pad].scan, pad_keys[pad].ascii);
    if (pad == PAD_KEYS - 1) set_focus(NULL);
    return;
  }
  if (popup_open) {
    int was  = popup_menu;
    int item = popup_item_at(x, y);
    if (item >= 0) {
      choose_item(item);
      return;
    }
    popup_open = 0;
    if (menu < 0 || menu == was) return;
  }
  if (menu >= 0) {
    open_menu(menu);
    return;
  }

  w = widget_at(top->root, x, y);
  if (!w || w->disabled) {
    set_focus(NULL);
    return;
  }
  set_focus(focusable(w) ? w : NULL);

  switch (w->type) {
  case BUTTON:
    pressed = w;                                     /* Acts when released */
    break;
  case SLIDER:
    pressed = w;
    drag(w, x, y);
    break;
  case TEXTBOX:
    if (w->nlines > w->visible && x >= w->x + w->w - SCROLLBAR_W - 1) {
      pressed = w;
      drag(w, x, y);
    }
    break;
  case DROPDOWN:
    if (w->step && x >= w->x + w->w - SPIN_W)
      change_value(w, *w->value + (y < w->y + w->h / 2 ? -w->step : w->step));
    else if (TOUCH || x >= dropdown_box_x(w)) open_dropdown(w);
    break;
  default:
    activate_widget(w);
    break;
  }
}

static void mouse_up(int x, int y)
{
  Widget *w = pressed;

  pressed = NULL;
  if (w && w->type == BUTTON && widget_at(top->root, x, y) == w) activate_widget(w);
}

static void mouse_wheel(int x, int y, int clicks)
{
  Widget *w = widget_at(top->root, x, y);

  if (popup_open) return;
  if (!w || w->type == BUTTON) w = find_type(top->root, TEXTBOX);
  if (!w || w->disabled) return;
  if (w->type == TEXTBOX)  scroll_to(w, w->scroll - 3 * clicks);
  if (w->type == DROPDOWN) change_value(w, *w->value - clicks);
}

/* ---------- Fingers ---------- */

/* A finger covers what it points at, and also moves the page. So most things only
   happen when it is lifted, and not when it has moved in between. */

#define FINGER_SLOP 6

static struct { int down, moving, x, y; } finger;

static int on_scrollbar(const Widget *w, int x)
{
  return w->type == TEXTBOX && w->nlines > w->visible && x >= w->x + w->w - SCROLLBAR_W - 1;
}

static void finger_down(int x, int y)
{
  Widget *w = widget_at(top->root, x, y);

  finger.down   = 1;
  finger.moving = 0;
  finger.x      = x;
  finger.y      = y;
  if (popup_open) item_selected = popup_item_at(x, y);
  else if (pad_key_at(x, y) == -2 && menu_at(x, y) < 0 && w && !w->disabled &&
           (w->type == BUTTON || w->type == SLIDER || on_scrollbar(w, x)))
    mouse_down(x, y);                                /* Shows a button pressed, or takes the knob */
}

static void finger_move(int x, int y)
{
  Widget *text = find_type(top->root, TEXTBOX);
  int     lines;

  if (!finger.down) return;
  if (popup_open) {
    item_selected = popup_item_at(x, y);
    return;
  }
  if (pressed && pressed->type != BUTTON) return;    /* The main loop moves the knob */
  if (!finger.moving) {
    if (abs(x - finger.x) <= FINGER_SLOP && abs(y - finger.y) <= FINGER_SLOP) return;
    finger.moving = 1;
    pressed       = NULL;
  }
  if (text && text->nlines > text->visible) {
    lines     = (finger.y - y) / line_height(text);
    scroll_to(text, text->scroll + lines);
    finger.y -= lines * line_height(text);
  }
  else {
    top->scroll += finger.y - y;                     /* layout_dialog() keeps it inside of the limits */
    finger.y     = y;
  }
}

/* May open or close dialogs */
static void finger_up(int x, int y)
{
  int item = popup_item_at(x, y);

  if (!finger.down) return;
  finger.down = 0;
  if (popup_open) {
    if (item >= 0)           choose_item(item);
    else if (!finger.moving) mouse_down(x, y);       /* Closes it, or opens another menu */
  }
  else if (pressed)        mouse_up(x, y);
  else if (!finger.moving) mouse_down(x, y);
}

/* ---------- Keyboard ---------- */

static Widget *find_hotkey(Widget *w, int ascii)
{
  Widget *child, *found;

  if (focusable(w) && label_hotkey(w->text) == ascii) return w;
  for (child = w->first; child; child = child->next)
    if ((found = find_hotkey(child, ascii))) return found;
  return NULL;
}

static Widget *find_button(Widget *w, const char *text)
{
  Widget *child, *found;

  if (w->type == BUTTON && !strcmp(w->text, text)) return w;
  for (child = w->first; child; child = child->next)
    if ((found = find_button(child, text))) return found;
  return NULL;
}

static void popup_key(int scan, int ascii)
{
  int i;

  switch (scan) {
  case KEY_ESC:
    popup_open = 0;
    return;
  case KEY_UP:
    item_selected = item_selected <= 0 ? nitems - 1 : item_selected - 1;
    return;
  case KEY_DOWN:
    item_selected = (item_selected + 1) % nitems;
    return;
  case KEY_LEFT:
  case KEY_RIGHT:
    if (popup_menu >= 0)
      open_menu((popup_menu + (scan == KEY_RIGHT ? 1 : top->nmenus - 1)) % top->nmenus);
    return;
  case KEY_ENTER:
  case KEY_SPACE:
    choose_item(item_selected);
    return;
  }
  for (i = 0; i < nitems; i++) {
    int key = label_hotkey(items[i].text);
    if (!key) key = tolower((unsigned char)items[i].text[0]);
    if (ascii && key == ascii) {
      if (popup_menu >= 0) choose_item(i);
      else                 item_selected = i;
      return;
    }
  }
}

static void handle_key(int key)
{
  int     scan  = key >> 8;
  int     ascii = key & 255;
  int     alt   = key_shifts & KB_ALT_FLAG;
  Widget *w     = top->focus;
  Widget *text  = find_type(top->root, TEXTBOX);
  int     i;

  if (popup_open) {
    popup_key(scan, ascii);
    return;
  }

  if (text && text->nlines > text->visible) {
    switch (scan) {
    case KEY_UP:   scroll_to(text, text->scroll - 1);             return;
    case KEY_DOWN: scroll_to(text, text->scroll + 1);             return;
    case KEY_PGUP: scroll_to(text, text->scroll - text->visible); return;
    case KEY_PGDN: scroll_to(text, text->scroll + text->visible); return;
    case KEY_HOME: scroll_to(text, 0);                            return;
    case KEY_END:  scroll_to(text, text->nlines);                 return;
    }
  }

  switch (scan) {
  case KEY_ESC:
    if (pad_is_open()) set_focus(NULL);
    else if (top->below) {                           /* The main menu stays */
      Widget *cancel = find_button(top->root, "C~ancel");
      if (cancel) activate_widget(cancel);
      else        CloseWin(NULL);
    }
#ifdef TOUCH_CONTROLS
    else sys_leave_to_background();                  /* What the back button does in other apps */
#endif
    return;
  case KEY_TAB:
    move_focus(key_shifts & KB_SHIFT_FLAG ? -1 : 1);
    return;
  case KEY_UP:
    move_focus(-1);
    return;
  case KEY_DOWN:
    move_focus(1);
    return;
  case KEY_LEFT:
  case KEY_RIGHT:
    if (w && (w->type == SLIDER || w->type == DROPDOWN)) {
      int step = w->type == SLIDER ? (w->max - w->min + 19) / 20 : 1;
      change_value(w, *w->value + (scan == KEY_RIGHT ? step : -step));
    }
    return;
  }

  if (w && w->type == EDIT && !alt &&
      (isdigit(ascii) || ascii == '\b' || ascii == '\r' || ascii == '-' || ascii == '.')) {
    edit_key(w, scan, ascii);
    return;
  }
  if (scan == KEY_ENTER || scan == KEY_SPACE) {
    if (w) activate_widget(w);
    return;
  }
  if (!ascii) return;

  for (i = 0; i < top->nmenus; i++) {
    if (label_hotkey(top->menus[i].text) == ascii) {
      open_menu(i);
      return;
    }
  }
  w = find_hotkey(top->root, ascii);
  if (w) {
    set_focus(w);
    if (w->type != DROPDOWN) activate_widget(w);
  }
}

/* ---------- Main loop ---------- */

static void run_events(void)
{
  unsigned int now = sys_msec();
  int   i = 0;

  while (i < nevents) {
    if ((int)(now - events[i].due) >= 0) {
      Event event = events[i];
      memmove(events + i, events + i + 1, (nevents - i - 1) * sizeof(Event));
      nevents--;
      event.proc(event.data);                        /* May add a new event */
    }
    else i++;
  }
}

void ProcessEvents(void)
{
  running = 1;
  set_repaint_proc(repaint_gui);
  while (running && top) {
    MouseEvent event;
    int        px, py, moved;

    draw_gui();
    pump_messages();
    run_events();

    mouse_window_pos(&px, &py);
    px = (int)(px / canvas_scale);
    py = (int)(py / canvas_scale);
    moved = px != mouse_cx || py != mouse_cy;
    mouse_cx = px;
    mouse_cy = py;
    if (TOUCH) {
      if (moved) finger_move(mouse_cx, mouse_cy);
    }
    else if (popup_open && moved) {          /* A resting mouse leaves the arrow keys alone */
      int item = popup_item_at(mouse_cx, mouse_cy);
      if (item >= 0) item_selected = item;
    }
    if (pressed) drag(pressed, mouse_cx, mouse_cy);

    while (running && top && next_mouse_event(&event)) {
      int x = (int)(event.x / canvas_scale);
      int y = (int)(event.y / canvas_scale);
      switch (event.type) {
      case MOUSE_DOWN:  if (TOUCH) finger_down(x, y); else mouse_down(x, y); break;
      case MOUSE_UP:    if (TOUCH) finger_up(x, y);   else mouse_up(x, y);   break;
      case MOUSE_WHEEL: mouse_wheel(x, y, event.wheel); break;
      }
      if (running && top) layout_all();              /* A new dialog may be open */
    }
    while (running && top && keypressed()) {
      handle_key(readkey());
      if (running && top) layout_all();
    }
  }
  set_repaint_proc(NULL);
}
