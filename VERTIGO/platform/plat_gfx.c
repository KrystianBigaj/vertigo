/*
    OpenGL port of the Vertigo flight simulator.
    Drawing primitives. Everything is turned into triangles.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#define TWO_PI         6.28318530718f
#define MAX_POLY_EDGES 64
#define MAX_CLIP       12

/* The first 16 are the standard EGA colors. The game sets up the rest. */
PALETTE default_palette = {
  { 0, 0, 0}, { 0, 0,42}, { 0,42, 0}, { 0,42,42},
  {42, 0, 0}, {42, 0,42}, {42,21, 0}, {42,42,42},
  {21,21,21}, {21,21,63}, {21,63,21}, {21,63,63},
  {63,21,21}, {63,21,63}, {63,63,21}, {63,63,63}
};

static unsigned int current_palette[256];

BITMAP *screen;
int     platform_screen_w = 640, platform_screen_h = 480;

/* ---------- Colors ---------- */

static unsigned int expand_level(int level)
{
  if (level < 0)  level = 0;
  if (level > 63) level = 63;
  return (unsigned int)(level * 255 / 63);
}

void set_palette(const PALETTE pal)
{
  int i;
  for (i = 0; i < 256; i++)
    current_palette[i] = 0xFF000000u | expand_level(pal[i].r)
                       | expand_level(pal[i].g) << 8 | expand_level(pal[i].b) << 16;
}

int makecol(int r, int g, int b)
{
  return COLOR_IS_RGB | (r & 255) | (g & 255) << 8 | (b & 255) << 16;
}

int makeacol(int r, int g, int b, int a)
{
  return makecol(r, g, b) | (int)((unsigned int)(127 - (a & 255) / 2) << 25);
}

int makelight(int r, int g, int b)
{
  return COLOR_IS_LIGHT | (r & 255) | (g & 255) << 8 | (b & 255) << 16;
}

/* The brightest of the three colors */
static unsigned int peak(unsigned int color)
{
  unsigned int r = color & 255, g = color >> 8 & 255, b = color >> 16 & 255;
  if (g > r) r = g;
  return b > r ? b : r;
}

/* Multiplied by alpha, the color is what reaches the eye, and alpha is how much gets
   lost of what is behind. So light needs no other way of blending, only less alpha.
   With none at all, an orange flame would turn pink in front of the blue sky, and
   yellow in front of a meadow. */
unsigned int resolve_color(unsigned int color)
{
  if (color & COLOR_IS_RGB) {
    unsigned int alpha = 255 - (color >> 25) * 255 / 127;
    return alpha << 24 | (color & 255) * alpha / 255
         | (color >> 8 & 255) * alpha / 255 << 8 | (color >> 16 & 255) * alpha / 255 << 16;
  }
  if (color & COLOR_IS_LIGHT) return peak(color) * 3 / 4 << 24 | (color & 0xFFFFFF);
  return current_palette[color & 255];
}

/* ---------- Bitmaps ---------- */

BITMAP *create_bitmap(int w, int h)
{
  BITMAP *bmp = calloc(1, sizeof(BITMAP));
  if (bmp) {
    bmp->w = w;
    bmp->h = h;
    bmp->is_page = (w == SCREEN_W && h == SCREEN_H);
  }
  return bmp;
}

void destroy_bitmap(BITMAP *bmp)
{
  if (!bmp) return;
  free(bmp->vertices);
  free(bmp);
}

void reset_bitmap(BITMAP *bmp)
{
  bmp->count = bmp->blend_from = bmp->blend_to = 0;
}

static Vertex *add_vertices(BITMAP *bmp, int n)
{
  Vertex *result;

  if (bmp->count + n > bmp->capacity) {
    int     capacity = bmp->capacity ? bmp->capacity * 2 : 1024;
    Vertex *grown;

    while (capacity < bmp->count + n) capacity *= 2;
    grown = realloc(bmp->vertices, capacity * sizeof(Vertex));
    if (!grown) {
      allegro_message("Not enough memory for graphics.");
      exit(1);
    }
    bmp->vertices = grown;
    bmp->capacity = capacity;
  }
  result = bmp->vertices + bmp->count;
  bmp->count += n;
  return result;
}

static void add_shaded_triangle(BITMAP *bmp, const float *a, const float *b, const float *c,
                                int color_a, int color_b, int color_c)
{
  Vertex *v = add_vertices(bmp, 3);
  v[0].x = a[0]; v[0].y = a[1]; v[0].color = color_a;
  v[1].x = b[0]; v[1].y = b[1]; v[1].color = color_b;
  v[2].x = c[0]; v[2].y = c[1]; v[2].color = color_c;

  if (SHOWS_BACKGROUND(color_a) || SHOWS_BACKGROUND(color_b) || SHOWS_BACKGROUND(color_c)) {
    if (!bmp->blend_to) bmp->blend_from = bmp->count - 3;
    bmp->blend_to = bmp->count;
  }
}

static void add_triangle(BITMAP *bmp, float x1, float y1, float x2, float y2,
                         float x3, float y3, int color)
{
  const float a[2] = {x1, y1}, b[2] = {x2, y2}, c[2] = {x3, y3};
  add_shaded_triangle(bmp, a, b, c, color, color, color);
}

static void add_box(BITMAP *bmp, float x1, float y1, float x2, float y2, int color)
{
  add_triangle(bmp, x1, y1, x2, y1, x2, y2, color);
  add_triangle(bmp, x1, y1, x2, y2, x1, y2, color);
}

void clear_to_color(BITMAP *bmp, int color)
{
  float mx = bmp->is_page ? screen_margin_x() : 0;
  float my = bmp->is_page ? screen_margin_y() : 0;

  reset_bitmap(bmp);
  add_box(bmp, -mx, -my, bmp->w + mx, bmp->h + my, color);
}

/* Cut a polygon by one side of a rectangle. axis: 0=x, 1=y. */
static int clip_side(const float in[][2], int n, float out[][2],
                     int axis, float limit, float sign)
{
  int i, count = 0;

  for (i = 0; i < n; i++) {
    const float *a  = in[i];
    const float *b  = in[(i + 1) % n];
    float        da = sign * (a[axis] - limit);
    float        db = sign * (b[axis] - limit);

    if (da >= 0) {
      out[count][0] = a[0];
      out[count][1] = a[1];
      count++;
    }
    if ((da >= 0) != (db >= 0)) {
      float t = da / (da - db);
      out[count][0] = a[0] + t * (b[0] - a[0]);
      out[count][1] = a[1] + t * (b[1] - a[1]);
      count++;
    }
  }
  return count;
}

void blit(BITMAP *src, BITMAP *dst, float sx, float sy, float dx, float dy, float w, float h)
{
  float move_x = dx - sx;
  float move_y = dy - sy;
  float left = dx, top = dy, right = dx + w, bottom = dy + h;
  int   i, j, side;

  if (dst == screen && src->is_page) {
    /* A complete frame: show it */
    reset_bitmap(screen);
    if (src->count)
      memcpy(add_vertices(screen, src->count), src->vertices, src->count * sizeof(Vertex));
    screen->blend_from = src->blend_from;
    screen->blend_to   = src->blend_to;
    present_screen();
    return;
  }

  for (i = 0; i < src->count; i += 3) {
    const Vertex *v = src->vertices + i;
    float poly[2][MAX_CLIP][2];
    int   n = 3, inside = 1;

    for (j = 0; j < 3; j++) {
      float x = v[j].x + move_x;
      float y = v[j].y + move_y;
      poly[0][j][0] = x;
      poly[0][j][1] = y;
      if (x < left || x > right || y < top || y > bottom) inside = 0;
    }
    if (inside) {
      add_shaded_triangle(dst, poly[0][0], poly[0][1], poly[0][2],
                          v[0].color, v[1].color, v[2].color);
      continue;
    }
    /* One color is enough here, as only the instruments are copied this way */
    for (side = 0; side < 4 && n > 0; side++) {
      static const int   axis[4] = {0, 0, 1, 1};
      static const float sign[4] = {1, -1, 1, -1};
      const float limit[4] = {left, right, top, bottom};
      n = clip_side((const float (*)[2])poly[side & 1], n, poly[!(side & 1)],
                    axis[side], limit[side], sign[side]);
    }
    for (j = 2; j < n; j++)
      add_triangle(dst, poly[0][0][0], poly[0][0][1], poly[0][j - 1][0], poly[0][j - 1][1],
                   poly[0][j][0], poly[0][j][1], v->color);
  }
}

/* ---------- Lines and boxes ---------- */

void putpixel(BITMAP *bmp, float x, float y, int color)
{
  add_box(bmp, x - 0.5f, y - 0.5f, x + 0.5f, y + 0.5f, color);
}

void line(BITMAP *bmp, float x1, float y1, float x2, float y2, int color)
{
  float dx = x2 - x1;
  float dy = y2 - y1;
  float length = sqrtf(dx * dx + dy * dy);

  if (length < 0.01f) {
    putpixel(bmp, x1, y1, color);
    return;
  }
  /* One pixel wide, and half a pixel longer at both ends */
  dx *= 0.5f / length;
  dy *= 0.5f / length;
  add_triangle(bmp, x1 - dx - dy, y1 - dy + dx, x1 - dx + dy, y1 - dy - dx,
               x2 + dx + dy, y2 + dy - dx, color);
  add_triangle(bmp, x1 - dx - dy, y1 - dy + dx, x2 + dx + dy, y2 + dy - dx,
               x2 + dx - dy, y2 + dy + dx, color);
}

void rect(BITMAP *bmp, float x1, float y1, float x2, float y2, int color)
{
  line(bmp, x1, y1, x2, y1, color);
  line(bmp, x2, y1, x2, y2, color);
  line(bmp, x2, y2, x1, y2, color);
  line(bmp, x1, y2, x1, y1, color);
}

void rectfill(BITMAP *bmp, float x1, float y1, float x2, float y2, int color)
{
  float t;

  if (x1 > x2) { t = x1; x1 = x2; x2 = t; }
  if (y1 > y2) { t = y1; y1 = y2; y2 = t; }

  if (x1 <= 0 && y1 <= 0 && x2 >= bmp->w && y2 >= bmp->h) {
    clear_to_color(bmp, color);      /* Hides everything drawn so far */
    return;
  }
  if (x2 - x1 < 1) { x1 = (x1 + x2 - 1) / 2; x2 = x1 + 1; }
  if (y2 - y1 < 1) { y1 = (y1 + y2 - 1) / 2; y2 = y1 + 1; }
  add_box(bmp, x1, y1, x2, y2, color);
}

/* ---------- Circles ---------- */

static int circle_segments(float radius)
{
  int n = (int)(radius * 1.5f) + 12;
  return n > 96 ? 96 : n;
}

void circlefill(BITMAP *bmp, float x, float y, float radius, int color)
{
  int   i, n = circle_segments(radius);
  float px = x + radius, py = y;

  for (i = 1; i <= n; i++) {
    float angle = TWO_PI * i / n;
    float qx = x + radius * cosf(angle);
    float qy = y + radius * sinf(angle);
    add_triangle(bmp, x, y, px, py, qx, qy, color);
    px = qx;
    py = qy;
  }
}

static void add_ring(BITMAP *bmp, float x, float y, float radius,
                     float start, float sweep, int color)
{
  float inner = radius - 0.5f, outer = radius + 0.5f;
  int   i, n = (int)(circle_segments(radius) * sweep / TWO_PI) + 1;
  float c1 = cosf(start), s1 = -sinf(start);

  if (inner < 0) inner = 0;
  for (i = 1; i <= n; i++) {
    float angle = start + sweep * i / n;
    float c2 = cosf(angle), s2 = -sinf(angle);          /* Y points down */
    add_triangle(bmp, x + inner * c1, y + inner * s1, x + outer * c1, y + outer * s1,
                 x + outer * c2, y + outer * s2, color);
    add_triangle(bmp, x + inner * c1, y + inner * s1, x + outer * c2, y + outer * s2,
                 x + inner * c2, y + inner * s2, color);
    c1 = c2;
    s1 = s2;
  }
}

void circle(BITMAP *bmp, float x, float y, float radius, int color)
{
  add_ring(bmp, x, y, radius, 0, TWO_PI, color);
}

/* Anticlockwise from ang1 to ang2, 256 units to a full circle */
void arc(BITMAP *bmp, float x, float y, fixed ang1, fixed ang2, float radius, int color)
{
  float start = ang1 / 65536.0f / 256.0f * TWO_PI;
  float sweep = fmodf((ang2 - ang1) / 65536.0f / 256.0f, 1.0f) * TWO_PI;

  if (sweep < 0) sweep += TWO_PI;
  add_ring(bmp, x, y, radius, start, sweep, color);
}

/* ---------- Polygons ---------- */

static float cross(const float *a, const float *b, const float *c)
{
  return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

static int point_in_triangle(const float *p, const float *a, const float *b, const float *c)
{
  /* The triangle has positive orientation */
  return cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0;
}

void polygon(BITMAP *bmp, int vertices, const float *points, int color)
{
  int   index[MAX_POLY_EDGES];
  int   i, n = vertices, convex = 1;
  float area = 0;

  if (n < 3) return;
  if (n == 3) {                      /* Most of them, as the landscape is made of triangles */
    add_triangle(bmp, points[0], points[1], points[2], points[3], points[4], points[5], color);
    return;
  }
  if (n > MAX_POLY_EDGES) n = MAX_POLY_EDGES;

  for (i = 0; i < n; i++) {
    const float *a = points + 2 * i;
    const float *b = points + 2 * ((i + 1) % n);
    area += a[0] * b[1] - a[1] * b[0];
  }
  for (i = 0; i < n; i++)            /* Give it positive orientation */
    index[i] = area >= 0 ? i : n - 1 - i;

  for (i = 0; i < n && convex; i++)
    if (cross(points + 2 * index[i], points + 2 * index[(i + 1) % n],
              points + 2 * index[(i + 2) % n]) < 0) convex = 0;

  /* Cut off ears until the rest is convex */
  while (!convex && n > 3) {
    int found = 0;

    for (i = 0; i < n && !found; i++) {
      const float *a = points + 2 * index[(i + n - 1) % n];
      const float *b = points + 2 * index[i];
      const float *c = points + 2 * index[(i + 1) % n];
      int j, is_ear = cross(a, b, c) > 0;

      for (j = 0; j < n && is_ear; j++) {
        const float *p = points + 2 * index[j];
        if (p != a && p != b && p != c && point_in_triangle(p, a, b, c)) is_ear = 0;
      }
      if (is_ear) {
        add_triangle(bmp, a[0], a[1], b[0], b[1], c[0], c[1], color);
        memmove(index + i, index + i + 1, (n - i - 1) * sizeof(int));
        n--;
        found = 1;
      }
    }
    if (!found) break;               /* Crosses itself: do the best we can */
    convex = 1;
    for (i = 0; i < n && convex; i++)
      if (cross(points + 2 * index[i], points + 2 * index[(i + 1) % n],
                points + 2 * index[(i + 2) % n]) < 0) convex = 0;
  }

  for (i = 2; i < n; i++) {
    const float *a = points + 2 * index[0];
    const float *b = points + 2 * index[i - 1];
    const float *c = points + 2 * index[i];
    add_triangle(bmp, a[0], a[1], b[0], b[1], c[0], c[1], color);
  }
}

void shaded_polygon(BITMAP *bmp, int vertices, const float *points, const int *colors)
{
  int i;
  for (i = 2; i < vertices; i++)
    add_shaded_triangle(bmp, points, points + 2 * i - 2, points + 2 * i,
                        colors[0], colors[i - 1], colors[i]);
}

/* ---------- Text ---------- */

typedef struct Glyph {
  int                  w, h;
  const unsigned char *bits;                /* Rows of (w+7)/8 bytes */
} Glyph;

typedef struct GlyphRange {
  int    first, last;
  Glyph *glyphs;
} GlyphRange;

struct FONT {
  int            nranges, height;
  GlyphRange    *ranges;
  unsigned char *data;
};

FONT *font;

static const Glyph *find_glyph(const FONT *f, int ch)
{
  int i;
  for (i = 0; i < f->nranges; i++)
    if (ch >= f->ranges[i].first && ch <= f->ranges[i].last)
      return f->ranges[i].glyphs + (ch - f->ranges[i].first);
  return NULL;
}

int text_mode(int mode)
{
  return mode;                              /* Always transparent */
}

int text_height(const FONT *f)
{
  return f->height;
}

int text_length(const FONT *f, const char *str)
{
  int length = 0;
  for (; *str; str++) {
    const Glyph *g = find_glyph(f, (unsigned char)*str);
    if (g) length += g->w;
  }
  return length;
}

void textout(BITMAP *bmp, const FONT *f, const char *str, float x, float y, int color)
{
  for (; *str; str++) {
    const Glyph *g = find_glyph(f, (unsigned char)*str);
    int row, col, stride;

    if (!g) continue;
    stride = (g->w + 7) / 8;
    for (row = 0; row < g->h; row++) {
      const unsigned char *bits = g->bits + row * stride;
      for (col = 0; col < g->w; col++) {
        int start = col;
        while (col < g->w && (bits[col / 8] & (0x80 >> (col & 7)))) col++;
        if (col > start)
          add_box(bmp, x + start, y + row, x + col, y + row + 1, color);
      }
    }
    x += g->w;
  }
}

void textprintf(BITMAP *bmp, const FONT *f, float x, float y, int color, const char *format, ...)
{
  char    text[512];
  va_list args;

  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  textout(bmp, f, text, x, y, color);
  if (bmp == screen) present_screen();
}

/* ---------- Allegro data files, just enough to read the fonts ---------- */

typedef struct Reader {
  const unsigned char *p, *end;
} Reader;

static unsigned int read_number(Reader *r, int bytes)
{
  unsigned int value = 0;
  while (bytes-- > 0) {
    value <<= 8;
    if (r->p < r->end) value |= *r->p++;
  }
  return value;
}

static void free_font(FONT *f)
{
  int i;
  if (!f) return;
  for (i = 0; f->ranges && i < f->nranges; i++) free(f->ranges[i].glyphs);
  free(f->ranges);
  free(f->data);
  free(f);
}

static FONT *parse_font(const unsigned char *source, unsigned int size)
{
  FONT  *f = calloc(1, sizeof(FONT));
  Reader r;
  int    i, j;

  if (!f) return NULL;
  f->data = malloc(size);
  if (!f->data) goto fail;
  memcpy(f->data, source, size);
  r.p   = f->data;
  r.end = f->data + size;

  if (read_number(&r, 2) != 0) goto fail;   /* Only the multi-range format */
  f->nranges = read_number(&r, 2);
  f->ranges  = calloc(f->nranges, sizeof(GlyphRange));
  if (!f->ranges) goto fail;

  for (i = 0; i < f->nranges; i++) {
    GlyphRange *range = f->ranges + i;
    if (read_number(&r, 1) != 1) goto fail;                   /* Monochrome */
    range->first  = read_number(&r, 4);
    range->last   = read_number(&r, 4);
    if (range->last < range->first || range->last > 0xFFFF) goto fail;
    range->glyphs = calloc(range->last - range->first + 1, sizeof(Glyph));
    if (!range->glyphs) goto fail;
    for (j = 0; j <= range->last - range->first; j++) {
      Glyph *g = range->glyphs + j;
      int    bytes;
      g->w    = read_number(&r, 2);
      g->h    = read_number(&r, 2);
      g->bits = r.p;
      bytes   = (g->w + 7) / 8 * g->h;
      if (bytes > r.end - r.p) goto fail;
      r.p += bytes;
      if (g->h > f->height) f->height = g->h;
    }
  }
  return f;

fail:
  free_font(f);
  return NULL;
}

#define DAT_ID(a,b,c,d) ((unsigned int)(a)<<24 | (b)<<16 | (c)<<8 | (d))
#define DAT_FILE_MAGIC   DAT_ID('s','l','h','.')
#define DAT_MAGIC        DAT_ID('A','L','L','.')
#define DAT_PROPERTY     DAT_ID('p','r','o','p')
#define DAT_FONT         DAT_ID('F','O','N','T')

DATAFILE *load_datafile(const char *filename)
{
  FILE          *fp = fopen(filename, "rb");
  unsigned char *data;
  long           size;
  Reader         r;
  DATAFILE      *result;
  int            i, count;

  if (!fp) return NULL;
  fseek(fp, 0, SEEK_END);
  size = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  data = malloc(size);
  if (!data || fread(data, 1, size, fp) != (size_t)size) {
    fclose(fp);
    free(data);
    return NULL;
  }
  fclose(fp);

  r.p   = data;
  r.end = data + size;
  if (read_number(&r, 4) != DAT_FILE_MAGIC || read_number(&r, 4) != DAT_MAGIC) {
    free(data);
    return NULL;
  }
  count  = read_number(&r, 4);
  result = calloc(count + 1, sizeof(DATAFILE));                /* Ends with a zeroed entry */

  for (i = 0; result && i < count && r.p < r.end; ) {
    unsigned int type = read_number(&r, 4);
    unsigned int id, length;

    if (type == DAT_PROPERTY) {
      id     = read_number(&r, 4);
      length = read_number(&r, 4);
      if (length > (unsigned int)(r.end - r.p)) break;
      if (id == DAT_ID('N','A','M','E')) {
        unsigned int n = length < sizeof(result->name) - 1 ? length : sizeof(result->name) - 1;
        memcpy(result[i].name, r.p, n);
        result[i].name[n] = 0;
      }
      r.p += length;
    }
    else {
      length = read_number(&r, 4);
      read_number(&r, 4);                                      /* Unpacked size */
      if (length > (unsigned int)(r.end - r.p)) break;
      result[i].type = type;
      result[i].size = length;
      if (type == DAT_FONT) result[i].dat = parse_font(r.p, length);
      r.p += length;
      i++;
    }
  }
  free(data);

  if (result) {
    DATAFILE *entry = find_datafile_object(result, "fnt8x8");
    if (entry) font = entry->dat;                              /* Stands in for Allegro's own font */
  }
  return result;
}

void unload_datafile(DATAFILE *dat)
{
  int i;
  if (!dat) return;
  for (i = 0; dat[i].type; i++)
    if (dat[i].type == DAT_FONT) free_font(dat[i].dat);
  free(dat);
  font = NULL;
}

DATAFILE *find_datafile_object(const DATAFILE *dat, const char *name)
{
  int i;
  for (i = 0; dat[i].type; i++)
    if (!strcasecmp(dat[i].name, name)) return (DATAFILE *)(dat + i);
  return NULL;
}

void free_gfx(void)
{
  destroy_bitmap(screen);
  screen = NULL;
}
