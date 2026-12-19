#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
  uint32_t t;
  float a[3];
  uint8_t wear;
} Sample;
typedef struct {
  Sample history[128];
  unsigned count;
  uint32_t impact, low, step, steps, deadline, hold, cancel, quiet, lastPPG;
  bool active, fall, armed, held;
  unsigned rms, repeat;
  int correlation;
  int8_t trace[124];
  uint8_t wear, hr, oxygen;
  int contact, n;
  unsigned skipped;
  float gravity, smooth;
  unsigned cadence, interval, last_motion, settle;
  bool inhibit;
  float red[200], ir[200];
  const char *quality;
  float before[3], post[3], activity, prev, threshold;
} Core;
void ppg_sample(Core *, uint32_t, uint32_t, uint32_t);
void acceleration(Core *, uint32_t, const float *);
int buttons(Core *, uint32_t, bool, bool);
