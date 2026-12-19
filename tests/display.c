#include "core.h"
#include "ui.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static Frame f;
static void dump(View v, unsigned page, const char *file) {
  v.page = page;
  render(f, &v);
  FILE *out = fopen(file, "wb");
  assert(out);
  assert(fwrite(f, 1, sizeof f, out) == 1024);
  fclose(out);
}
int main(void) {
  View v = {.battery = 255, .hr = 255, .oxygen = 255, .imu = true};
  dump(v, HOME, "home.bin");
  dump(v, HEALTH, "health.bin");
  dump(v, ACTIVITY, "activity.bin");
  dump(v, LINK, "link.bin");
  v.seconds = 10;
  dump(v, COUNTDOWN, "fall.bin");
  dump(v, ALERT, "alert.bin");
  v.seconds = 60;
  dump(v, CONFIG, "setup.bin");
  dump(v, BORDER, "border.bin");
  for (int x = 0; x < 128; x++)
    assert((f[0][x] & 1) && (f[7][x] & 128));
  for (int p = 0; p < 8; p++)
    assert(f[p][0] == 255 && f[p][127] == 255);
  dump(v, CHECKER, "check.bin");
  Frame first;
  memcpy(first, f, sizeof f);
  dump(v, INVERSE, "inverse.bin");
  for (int p = 0; p < 8; p++)
    for (int x = 0; x < 128; x++) {
      assert((first[p][x] ^ f[p][x]) == 255);
      assert(first[p][x] == (x % 2 ? 0xaa : 0x55));
    }
  puts("PASS 1024 bytes, 4 edges, 8192 alternating pixels and inverse");
  v.synced = v.wifi = v.ble = v.pending = true;
  v.key = 1000000;
  v.battery = 100;
  v.steps = UINT32_MAX;
  v.wear = 2;
  v.hr = 180;
  v.oxygen = 100;
  strcpy(v.clock, "23:59");
  strcpy(v.date, "31/12/2099");
  for (unsigned p = 0; p <= ALERT; p++) {
    v.page = p;
    render(f, &v);
  }
  v.page=WAVE; v.quality="NO RHYTHM"; v.rms=262143; v.repeat=100;
  for(int k=0;k<124;k++) v.trace[k]=k%2 ? 12 : -12;
  render(f,&v);
  puts("PASS maximum width and pairing bounds (host fixtures only)");
  Core c = {0};
  for (unsigned i = 1; i <= 60000; i++) {
    float a[] = {.01f * sinf(i), .02f * cosf(i),
                 1 + .035f * sinf(i * .37f) + (i % 521 == 0 ? .5f : 0)};
    acceleration(&c, i * 10, a);
  }
  assert(!c.steps);
  puts("PASS 600 s synthetic rest + isolated spikes: 0 added");
  for (unsigned i = 1; i <= 1100; i++) {
    float a[] = {0, 0, 1 + .30f * sinf(i * .125663706f)};
    acceleration(&c, 600000 + i * 10, a);
  }
  printf("Synthetic cadence 2 Hz for 11 s: %u steps\n", c.steps);
  assert(c.steps >= 20 && c.steps <= 22);
}
