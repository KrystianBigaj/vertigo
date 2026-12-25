/*
    OpenGL port of the Vertigo flight simulator.
    Software mixer and WAV files.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <math.h>
#include <stdint.h>

#define NVOICES    32
#define VOICE_GAIN 0.5f
#define MIX_FRAMES 512

struct SAMPLE {
  int    rate, length;
  float *data;                             /* Mono, -1 to 1 */
};

typedef struct Voice {
  const SAMPLE *sample;                    /* NULL when free */
  double        position, step;
  float         left, right;
  int           loop;
} Voice;

static DIGI_DRIVER driver = {sys_sound_name, sys_sound_description};
DIGI_DRIVER *digi_driver = &driver;

static Voice voices[NVOICES];
static int   sound_open;
int          output_rate = OUTPUT_RATE;

/* ---------- Mixing ---------- */

static short to_output(float value)
{
  value = tanhf(value);                    /* Limits the sum of many voices smoothly */
  return (short)(value * 32767);
}

static void mix_block(short *out, int frames)
{
  float sum[MIX_FRAMES][2] = {0};
  int   i, frame;

  for (i = 0; i < NVOICES; i++) {
    Voice *v = voices + i;

    for (frame = 0; v->sample && frame < frames; frame++) {
      const SAMPLE *s = v->sample;
      int   index = (int)v->position;
      int   next  = index + 1;
      float t     = (float)(v->position - index);
      float value;

      if (next >= s->length) next = v->loop ? 0 : index;
      value = s->data[index] * (1 - t) + s->data[next] * t;
      sum[frame][0] += value * v->left;
      sum[frame][1] += value * v->right;

      v->position += v->step;
      if (v->position >= s->length) {
        if (v->loop) v->position = fmod(v->position, s->length);
        else         v->sample = NULL;
      }
    }
  }

  for (frame = 0; frame < frames; frame++) {
    *out++ = to_output(sum[frame][0]);
    *out++ = to_output(sum[frame][1]);
  }
}

void mix_audio(short *out, int frames)
{
  while (frames > 0) {
    int n = frames < MIX_FRAMES ? frames : MIX_FRAMES;
    mix_block(out, n);
    out    += 2 * n;
    frames -= n;
  }
}

int install_sound(int digi, int midi, const char *cfg_path)
{
  (void)digi;
  (void)midi;
  (void)cfg_path;
  sound_open = sys_open_sound();
  return sound_open ? 0 : -1;
}

void shutdown_sound(void)
{
  if (sound_open) sys_close_sound();
  sound_open = 0;
}

/* ---------- Samples ---------- */

SAMPLE *load_sample(const char *filename)
{
  FILE          *fp = fopen(filename, "rb");
  unsigned char  id[4], chunk[8];
  unsigned char  format[16] = {0};
  unsigned char *raw = NULL;
  SAMPLE        *result = NULL;
  uint32_t       size, data_size = 0;
  int            channels, bits, frame_bytes, i;

  if (!fp) return NULL;
  if (fread(chunk, 1, 8, fp) != 8 || memcmp(chunk, "RIFF", 4) ||
      fread(id, 1, 4, fp) != 4 || memcmp(id, "WAVE", 4)) goto done;

  while (!raw && fread(chunk, 1, 8, fp) == 8) {
    memcpy(&size, chunk + 4, 4);
    if (!memcmp(chunk, "fmt ", 4) && size >= sizeof(format)) {
      if (fread(format, 1, sizeof(format), fp) != sizeof(format)) goto done;
      fseek(fp, (long)(size - sizeof(format) + (size & 1)), SEEK_CUR);
    }
    else if (!memcmp(chunk, "data", 4)) {
      long here = ftell(fp), end;
      fseek(fp, 0, SEEK_END);
      end = ftell(fp);
      fseek(fp, here, SEEK_SET);
      if (size > (uint32_t)(end - here)) size = (uint32_t)(end - here);
      raw = malloc(size + 1);
      if (!raw) goto done;
      data_size = (uint32_t)fread(raw, 1, size, fp);
    }
    else fseek(fp, (long)(size + (size & 1)), SEEK_CUR);
  }

  channels    = format[2] | format[3] << 8;
  bits        = format[14] | format[15] << 8;
  frame_bytes = channels * bits / 8;
  if (!raw || format[0] != 1 /* PCM */ || (bits != 8 && bits != 16) || !frame_bytes) goto done;

  result = calloc(1, sizeof(SAMPLE));
  if (!result) goto done;
  memcpy(&result->rate, format + 4, 4);
  result->length = data_size / frame_bytes;
  result->data   = malloc((result->length + 1) * sizeof(float));
  if (!result->data || !result->length) {
    free(result->data);
    free(result);
    result = NULL;
    goto done;
  }
  for (i = 0; i < result->length; i++) {             /* First channel only */
    const unsigned char *p = raw + i * frame_bytes;
    result->data[i] = bits == 8 ? (p[0] - 128) / 128.0f
                                : (short)(p[0] | p[1] << 8) / 32768.0f;
  }

done:
  free(raw);
  fclose(fp);
  return result;
}

static void set_voice(Voice *v, int vol, int pan, int freq, int loop)
{
  float gain = VOICE_GAIN * (vol < 0 ? 0 : vol > 255 ? 255 : vol) / 255.0f;

  if (pan < 0)   pan = 0;
  if (pan > 255) pan = 255;
  v->left  = gain * (pan > 128 ? (255 - pan) / 127.0f : 1);
  v->right = gain * (pan < 128 ? pan / 128.0f : 1);
  v->step  = (double)v->sample->rate / output_rate * (freq < 1 ? 1 : freq) / 1000;
  v->loop  = loop;
}

int play_sample(SAMPLE *spl, int vol, int pan, int freq, int loop)
{
  int i, voice = -1;

  if (!sound_open || !spl) return -1;
  sys_lock_sound();
  for (i = 0; i < NVOICES && voice < 0; i++) {
    if (!voices[i].sample) {
      voices[i].sample   = spl;
      voices[i].position = 0;
      set_voice(voices + i, vol, pan, freq, loop);
      voice = i;
    }
  }
  sys_unlock_sound();
  return voice;
}

void adjust_sample(SAMPLE *spl, int vol, int pan, int freq, int loop)
{
  int i;

  if (!sound_open || !spl) return;
  sys_lock_sound();
  for (i = 0; i < NVOICES; i++) {
    if (voices[i].sample == spl) {
      set_voice(voices + i, vol, pan, freq, loop);
      break;
    }
  }
  sys_unlock_sound();
}

void stop_sample(SAMPLE *spl)
{
  int i;

  if (!sound_open) return;
  sys_lock_sound();
  for (i = 0; i < NVOICES; i++)
    if (voices[i].sample == spl) voices[i].sample = NULL;
  sys_unlock_sound();
}

void destroy_sample(SAMPLE *spl)
{
  if (!spl) return;
  stop_sample(spl);
  free(spl->data);
  free(spl);
}
