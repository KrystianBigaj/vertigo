/*
    OpenGL port of the Vertigo flight simulator.
    Renderer for OpenGL 3.3 core and OpenGL ES 3.0: one shader, one vertex buffer,
    multisampling.

    The game sorts its polygons by distance itself, so there is no depth
    buffer. Triangles only have to be drawn in the order they arrive.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <stddef.h>
#include <stdint.h>

/* ---------- The part of OpenGL that is used ---------- */

/* Declared here because the headers differ between systems. All functions
   are looked up when the game starts. */

typedef unsigned int  GLenum, GLuint, GLbitfield;
typedef int           GLint, GLsizei;
typedef unsigned char GLboolean;
typedef float         GLfloat;

#ifdef _WIN32
#  define GL_CALL __stdcall
#else
#  define GL_CALL
#endif

#define GL_FALSE                 0
#define GL_TRUE                  1
#define GL_ONE                   1
#define GL_TRIANGLES             0x0004
#define GL_ONE_MINUS_SRC_ALPHA   0x0303
#define GL_CULL_FACE             0x0B44
#define GL_DEPTH_TEST            0x0B71
#define GL_BLEND                 0x0BE2
#define GL_UNSIGNED_BYTE         0x1401
#define GL_FLOAT                 0x1406
#define GL_NEAREST               0x2600
#define GL_COLOR_BUFFER_BIT      0x4000
#define GL_RGBA8                 0x8058
#define GL_MULTISAMPLE           0x809D
#define GL_ARRAY_BUFFER          0x8892
#define GL_STREAM_DRAW           0x88E0
#define GL_FRAGMENT_SHADER       0x8B30
#define GL_VERTEX_SHADER         0x8B31
#define GL_COMPILE_STATUS        0x8B81
#define GL_LINK_STATUS           0x8B82
#define GL_READ_FRAMEBUFFER      0x8CA8
#define GL_DRAW_FRAMEBUFFER      0x8CA9
#define GL_FRAMEBUFFER_COMPLETE  0x8CD5
#define GL_COLOR_ATTACHMENT0     0x8CE0
#define GL_FRAMEBUFFER           0x8D40
#define GL_RENDERBUFFER          0x8D41
#define GL_MAX_SAMPLES           0x8D57

#define GL_FUNCTIONS(X) \
  X(void,   glViewport,             (GLint x, GLint y, GLsizei w, GLsizei h)) \
  X(void,   glClearColor,           (GLfloat r, GLfloat g, GLfloat b, GLfloat a)) \
  X(void,   glClear,                (GLbitfield mask)) \
  X(void,   glEnable,               (GLenum what)) \
  X(void,   glDisable,              (GLenum what)) \
  X(void,   glBlendFunc,            (GLenum source, GLenum destination)) \
  X(void,   glGetIntegerv,          (GLenum what, GLint *value)) \
  X(void,   glDrawArrays,           (GLenum mode, GLint first, GLsizei count)) \
  X(void,   glGenVertexArrays,      (GLsizei n, GLuint *ids)) \
  X(void,   glBindVertexArray,      (GLuint id)) \
  X(void,   glGenBuffers,           (GLsizei n, GLuint *ids)) \
  X(void,   glBindBuffer,           (GLenum target, GLuint id)) \
  X(void,   glBufferData,           (GLenum target, intptr_t size, const void *data, GLenum usage)) \
  X(void,   glEnableVertexAttribArray, (GLuint index)) \
  X(void,   glVertexAttribPointer,  (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *offset)) \
  X(GLuint, glCreateShader,         (GLenum type)) \
  X(void,   glShaderSource,         (GLuint shader, GLsizei n, const char *const *text, const GLint *lengths)) \
  X(void,   glCompileShader,        (GLuint shader)) \
  X(void,   glGetShaderiv,          (GLuint shader, GLenum what, GLint *value)) \
  X(void,   glGetShaderInfoLog,     (GLuint shader, GLsizei size, GLsizei *length, char *log)) \
  X(void,   glDeleteShader,         (GLuint shader)) \
  X(GLuint, glCreateProgram,        (void)) \
  X(void,   glAttachShader,         (GLuint program, GLuint shader)) \
  X(void,   glLinkProgram,          (GLuint program)) \
  X(void,   glGetProgramiv,         (GLuint program, GLenum what, GLint *value)) \
  X(void,   glUseProgram,           (GLuint program)) \
  X(GLint,  glGetUniformLocation,   (GLuint program, const char *name)) \
  X(void,   glUniform2f,            (GLint location, GLfloat x, GLfloat y)) \
  X(void,   glGenFramebuffers,      (GLsizei n, GLuint *ids)) \
  X(void,   glBindFramebuffer,      (GLenum target, GLuint id)) \
  X(GLenum, glCheckFramebufferStatus, (GLenum target)) \
  X(void,   glFramebufferRenderbuffer, (GLenum target, GLenum attachment, GLenum rbtarget, GLuint id)) \
  X(void,   glBlitFramebuffer,      (GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter)) \
  X(void,   glGenRenderbuffers,     (GLsizei n, GLuint *ids)) \
  X(void,   glBindRenderbuffer,     (GLenum target, GLuint id)) \
  X(void,   glRenderbufferStorageMultisample, (GLenum target, GLsizei samples, GLenum format, GLsizei w, GLsizei h))

#define DECLARE_FUNCTION(ret, name, args) \
  typedef ret (GL_CALL *name##_type) args; \
  static name##_type name;
GL_FUNCTIONS(DECLARE_FUNCTION)

/* ---------- State ---------- */

typedef struct GpuVertex {
  float        x, y;
  unsigned int color;
} GpuVertex;

static int    ready;
static GLuint program, vertex_array, vertex_buffer, framebuffer, renderbuffer;
static GLint  scale_location, samples;
static int    buffer_w, buffer_h;
static GpuVertex *staging;
static int        staging_capacity;
static double     frame_time = 1.0 / 60;      /* Seconds a frame should be shown */

/* The graphics processors of phones draw one small tile of the picture at a time,
   and can reduce the samples of a tile before it goes to the memory. That only
   works when the window itself has them. With a buffer of our own, as on the other
   systems, all samples would have to travel to the memory and back. */
#ifdef OPENGL_ES
#  define MULTISAMPLED_WINDOW 1
#  define SHADER_VERSION "#version 300 es\nprecision highp float;\n"
#else
#  define MULTISAMPLED_WINDOW 0
#  define SHADER_VERSION "#version 330 core\n"
#endif

static const char vertex_source[] =
  SHADER_VERSION
  "layout(location = 0) in vec2 position;\n"
  "layout(location = 1) in vec4 color;\n"
  "uniform vec2 scale;\n"
  "out vec4 vertex_color;\n"
  "void main() {\n"
  "  vertex_color = color;\n"
  "  gl_Position = vec4(position.x * scale.x - 1.0, 1.0 - position.y * scale.y, 0.0, 1.0);\n"
  "}\n";

static const char fragment_source[] =
  SHADER_VERSION
  "in vec4 vertex_color;\n"
  "out vec4 fragment_color;\n"
  "void main() {\n"
  "  fragment_color = vertex_color;\n"
  "}\n";

/* ---------- Setup ---------- */

static int fail(const char *reason)
{
  snprintf(allegro_error, sizeof(allegro_error), "%s", reason);
  return 0;
}

static int compile_shader(GLenum type, const char *source)
{
  GLuint shader = glCreateShader(type);
  GLint  ok;

  glShaderSource(shader, 1, &source, NULL);
  glCompileShader(shader);
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glGetShaderInfoLog(shader, sizeof(allegro_error), NULL, allegro_error);
    return 0;
  }
  glAttachShader(program, shader);
  glDeleteShader(shader);
  return 1;
}

int gl_init(void)
{
  GLint ok;

#define LOAD_FUNCTION(ret, name, args) \
  if (!(name = (name##_type)sys_gl_function(#name))) \
    return fail("Missing OpenGL function: " #name);
  GL_FUNCTIONS(LOAD_FUNCTION)

  program = glCreateProgram();
  if (!compile_shader(GL_VERTEX_SHADER, vertex_source) ||
      !compile_shader(GL_FRAGMENT_SHADER, fragment_source)) return 0;
  glLinkProgram(program);
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok) return fail("Cannot link the OpenGL shaders.");
  scale_location = glGetUniformLocation(program, "scale");

  glGenVertexArrays(1, &vertex_array);
  glBindVertexArray(vertex_array);
  glGenBuffers(1, &vertex_buffer);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(GpuVertex),
                        (void *)offsetof(GpuVertex, x));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GpuVertex),
                        (void *)offsetof(GpuVertex, color));

  if (!MULTISAMPLED_WINDOW) {
    glGenFramebuffers(1, &framebuffer);
    glGenRenderbuffers(1, &renderbuffer);
    glGetIntegerv(GL_MAX_SAMPLES, &samples);
    if (samples > 8) samples = 8;
    glEnable(GL_MULTISAMPLE);
  }
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);         /* See resolve_color() */

  buffer_w = buffer_h = 0;
  ready    = 1;
  return 1;
}

void gl_shutdown(void)
{
  ready = 0;                                    /* The objects go with the context */
  free(staging);
  staging = NULL;
  staging_capacity = 0;
}

/* ---------- Showing a frame ---------- */

/* Stay close to 60 frames per second on any monitor. The time step of the
   flight model depends on the frame rate. When it is too short, the changes
   get lost in the rounding of large coordinates, and the game does not draw
   the gun sights when it is below 10 msec. */
static void update_swap_interval(void)
{
  static int last_refresh = -1;
  int        refresh = sys_refresh_rate(), interval;

  if (refresh == last_refresh) return;
  last_refresh = refresh;
  if (refresh < 30) refresh = 60;             /* Unknown */
  interval   = refresh > 90 ? (refresh + 30) / 60 : 1;
  frame_time = (double)interval / refresh;
  sys_swap_interval(interval);
}

/* The settings of the display driver may turn off waiting for the monitor.
   Then the time of a frame is kept here. When the driver does wait, this has
   nothing left to do, as it aims a little below the time of a frame. */
static void limit_frame_rate(void)
{
  static double last;
  double        due = last + frame_time * 0.96, now;

  while ((now = sys_seconds()) < due)
    sys_sleep(due - now > 0.002 ? (int)((due - now) * 1000) - 1 : 0);
  last = now;
}

static void resize_buffers(int width, int height)
{
  if (width == buffer_w && height == buffer_h) return;
  buffer_w = width;
  buffer_h = height;

  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
  for (;;) {
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE || samples == 0) break;
    samples /= 2;
  }
}

static unsigned int dim(unsigned int color, float brightness)
{
  unsigned int r = (unsigned int)((color       & 255) * brightness);
  unsigned int g = (unsigned int)((color >>  8 & 255) * brightness);
  unsigned int b = (unsigned int)((color >> 16 & 255) * brightness);
  return (color & 0xFF000000u) | r | g << 8 | b << 16;
}

/* Blending is on only where it is needed. The landscape is drawn from far to near, with
   a lot of it hidden in the end, and the graphics processors of phones skip what is
   hidden, but only if it cannot be seen through what is in front of it. */
static void draw_bitmap(const BITMAP *bmp, int first)
{
  if (bmp->blend_from > 0)
    glDrawArrays(GL_TRIANGLES, first, bmp->blend_from);
  if (bmp->blend_to > bmp->blend_from) {
    glEnable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES, first + bmp->blend_from, bmp->blend_to - bmp->blend_from);
    glDisable(GL_BLEND);
  }
  if (bmp->count > bmp->blend_to)
    glDrawArrays(GL_TRIANGLES, first + bmp->blend_to, bmp->count - bmp->blend_to);
}

void gl_present(const Layer *layers, int nlayers, int width, int height)
{
  int i, j, first, total = 0;
  GpuVertex *out;

  if (!ready || width <= 0 || height <= 0) {
    sys_sleep(10);                                  /* Minimized */
    return;
  }

  for (i = 0; i < nlayers; i++) total += layers[i].bmp->count;
  if (total > staging_capacity) {
    GpuVertex *grown = realloc(staging, total * 2 * sizeof(GpuVertex));
    if (!grown) return;
    staging = grown;
    staging_capacity = total * 2;
  }

  out = staging;
  for (i = 0; i < nlayers; i++) {
    const Layer  *layer = layers + i;
    const Vertex *in = layer->bmp->vertices;
    unsigned int  last = 0, resolved = resolve_color(0);
    int           start = 1;

    for (j = 0; j < layer->bmp->count; j++, in++, out++) {
      if (start || in->color != last) {
        last     = in->color;
        resolved = resolve_color(last);
        if (layer->brightness < 1) resolved = dim(resolved, layer->brightness);
        start    = 0;
      }
      out->x     = in->x * layer->scale + layer->offset_x;
      out->y     = in->y * layer->scale + layer->offset_y;
      out->color = resolved;
    }
  }

  update_swap_interval();
  if (!MULTISAMPLED_WINDOW) {
    resize_buffers(width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  }
  glViewport(0, 0, width, height);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);

  if (total) {
    glUseProgram(program);
    glUniform2f(scale_location, 2.0f / width, 2.0f / height);
    glBindVertexArray(vertex_array);
    glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
    glBufferData(GL_ARRAY_BUFFER, total * sizeof(GpuVertex), staging, GL_STREAM_DRAW);
    for (i = first = 0; i < nlayers; first += layers[i++].bmp->count)
      draw_bitmap(layers[i].bmp, first);
  }

  if (!MULTISAMPLED_WINDOW) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  }
  sys_swap_buffers();
  limit_frame_rate();
}
