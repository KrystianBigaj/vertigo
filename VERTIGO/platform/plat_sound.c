/*
    Windows/OpenGL port of the Vertigo flight simulator.
    Software mixer on top of waveOut.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "plat_internal.h"

#include <math.h>
#include <mmsystem.h>
#include <stdio.h>

#define OUTPUT_RATE   44100
#define BUFFER_FRAMES 512                  /* 12 msec */
#define NBUFFERS      6
#define NVOICES       32
#define VOICE_GAIN    0.5f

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

static DIGI_DRIVER driver = {"waveOut", "Windows software mixer"};
DIGI_DRIVER *digi_driver = &driver;

static HWAVEOUT         wave_out;
static HANDLE           mixer_thread, buffer_event;
static CRITICAL_SECTION lock;
static WAVEHDR          headers[NBUFFERS];
static short            buffers[NBUFFERS][BUFFER_FRAMES * 2];
static Voice            voices[NVOICES];
static volatile LONG    stopping;

/* ---------- Mixing ---------- */

static short to_output(float value)
{
  value = tanhf(value);                    /* Limits the sum of many voices smoothly */
  return (short)(value * 32767);
}

static void mix(short *out)
{
  float sum[BUFFER_FRAMES][2] = {0};
  int   i, frame;

  EnterCriticalSection(&lock);
  for (i = 0; i < NVOICES; i++) {
    Voice *v = voices + i;

    for (frame = 0; v->sample && frame < BUFFER_FRAMES; frame++) {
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
  LeaveCriticalSection(&lock);

  for (frame = 0; frame < BUFFER_FRAMES; frame++) {
    *out++ = to_output(sum[frame][0]);
    *out++ = to_output(sum[frame][1]);
  }
}

static DWORD WINAPI mixer_main(LPVOID unused)
{
  int i;

  (void)unused;
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  while (!stopping) {
    for (i = 0; i < NBUFFERS; i++) {
      if (headers[i].dwFlags & WHDR_DONE) {
        headers[i].dwFlags &= ~WHDR_DONE;
        mix((short *)headers[i].lpData);
        waveOutWrite(wave_out, headers + i, sizeof(WAVEHDR));
      }
    }
    WaitForSingleObject(buffer_event, 100);
  }
  return 0;
}

int install_sound(int digi, int midi, const char *cfg_path)
{
  WAVEFORMATEX format = {0};
  int          i;

  (void)digi;
  (void)midi;
  (void)cfg_path;

  format.wFormatTag      = WAVE_FORMAT_PCM;
  format.nChannels       = 2;
  format.nSamplesPerSec  = OUTPUT_RATE;
  format.wBitsPerSample  = 16;
  format.nBlockAlign     = 4;
  format.nAvgBytesPerSec = OUTPUT_RATE * 4;

  buffer_event = CreateEvent(NULL, 0, 0, NULL);
  if (waveOutOpen(&wave_out, WAVE_MAPPER, &format, (DWORD_PTR)buffer_event, 0,
                  CALLBACK_EVENT) != MMSYSERR_NOERROR) {
    snprintf(allegro_error, sizeof(allegro_error), "Cannot open the sound device.");
    CloseHandle(buffer_event);
    wave_out = NULL;
    return -1;
  }

  InitializeCriticalSection(&lock);
  for (i = 0; i < NBUFFERS; i++) {
    headers[i].lpData         = (LPSTR)buffers[i];
    headers[i].dwBufferLength = sizeof(buffers[i]);
    waveOutPrepareHeader(wave_out, headers + i, sizeof(WAVEHDR));
    headers[i].dwFlags |= WHDR_DONE;                 /* Ready to be filled */
  }
  stopping     = 0;
  mixer_thread = CreateThread(NULL, 0, mixer_main, NULL, 0, NULL);
  return 0;
}

void shutdown_sound(void)
{
  int i;

  if (!wave_out) return;
  InterlockedExchange(&stopping, 1);
  SetEvent(buffer_event);
  WaitForSingleObject(mixer_thread, INFINITE);
  CloseHandle(mixer_thread);
  waveOutReset(wave_out);
  for (i = 0; i < NBUFFERS; i++) waveOutUnprepareHeader(wave_out, headers + i, sizeof(WAVEHDR));
  waveOutClose(wave_out);
  CloseHandle(buffer_event);
  DeleteCriticalSection(&lock);
  wave_out = NULL;
}

/* ---------- Samples ---------- */

SAMPLE *load_sample(const char *filename)
{
  FILE          *fp = fopen(filename, "rb");
  unsigned char  id[4], chunk[8];
  unsigned char  format[16] = {0};
  unsigned char *raw = NULL;
  SAMPLE        *result = NULL;
  DWORD          size, data_size = 0;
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
      if (size > (DWORD)(end - here)) size = (DWORD)(end - here);
      raw = malloc(size + 1);
      if (!raw) goto done;
      data_size = (DWORD)fread(raw, 1, size, fp);
    }
    else fseek(fp, (long)(size + (size & 1)), SEEK_CUR);
  }

  channels    = format[2] | format[3] << 8;
  bits        = format[14] | format[15] << 8;
  frame_bytes = channels * bits / 8;
  if (!raw || format[0] != WAVE_FORMAT_PCM || (bits != 8 && bits != 16) || !frame_bytes) goto done;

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
  v->step  = (double)v->sample->rate / OUTPUT_RATE * (freq < 1 ? 1 : freq) / 1000;
  v->loop  = loop;
}

int play_sample(SAMPLE *spl, int vol, int pan, int freq, int loop)
{
  int i, voice = -1;

  if (!wave_out || !spl) return -1;
  EnterCriticalSection(&lock);
  for (i = 0; i < NVOICES && voice < 0; i++) {
    if (!voices[i].sample) {
      voices[i].sample   = spl;
      voices[i].position = 0;
      set_voice(voices + i, vol, pan, freq, loop);
      voice = i;
    }
  }
  LeaveCriticalSection(&lock);
  return voice;
}

void adjust_sample(SAMPLE *spl, int vol, int pan, int freq, int loop)
{
  int i;

  if (!wave_out || !spl) return;
  EnterCriticalSection(&lock);
  for (i = 0; i < NVOICES; i++) {
    if (voices[i].sample == spl) {
      set_voice(voices + i, vol, pan, freq, loop);
      break;
    }
  }
  LeaveCriticalSection(&lock);
}

void stop_sample(SAMPLE *spl)
{
  int i;

  if (!wave_out) return;
  EnterCriticalSection(&lock);
  for (i = 0; i < NVOICES; i++)
    if (voices[i].sample == spl) voices[i].sample = NULL;
  LeaveCriticalSection(&lock);
}

void destroy_sample(SAMPLE *spl)
{
  if (!spl) return;
  stop_sample(spl);
  free(spl->data);
  free(spl);
}
