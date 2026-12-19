#include "core.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void) {
  for (int k = 0; k < 4; k++) {
    Core c = {.wear = k == 2 ? 1 : 2};
    for (int t = 10; t <= 2000; t += 10) {
      float a[] = {t > 800 && k != 3 ? 1 : 0, 0,
                   t == 800            ? 4
                   : t < 800 || k == 3 ? 1
                                       : 0};
      acceleration(&c, t, a);
      if (t == 800)
        c.wear = 1;
    }
    assert(c.fall == (k < 2));
    buttons(&c, 2100, false, k == 1);
    buttons(&c, 2150, false, k == 1);
    assert(buttons(&c, 12000, false, false) == (k == 0));
  }
  Core c = {0};
  buttons(&c, 1, true, false);
  assert(buttons(&c, 3001, true, false) == 2);
  assert(!buttons(&c, 5000, true, false));
  for (int j = 0; j < 849; j++) {
    double s = sin(j * 6.283185307 / 100);
    ppg_sample(&c, 10 * j, 50000 + 300 * s, 60000 + 600 * s);
  }
  assert(c.wear == 2 && c.hr == 60 && c.oxygen == 95);
  for (int j = 849; j < 1649; j++)
    ppg_sample(&c, 10 * j, 50000, 60000);
  assert(c.hr == 255 && c.oxygen == 255);
  Core weak = {0};
  for (int j=0;j<849;j++) {
    double wave = sin(j * 6.283185307 * 1.25 / 100);
    ppg_sample(&weak,10*j,50000,102793+200*wave);
  }
  assert(weak.hr==75 && weak.oxygen==255);
  for (int j=849;j<1649;j++)
    ppg_sample(&weak,10*j,50000,102793+(j%2));
  assert(weak.hr==255 && weak.oxygen==255);
  puts("PASS weak periodic IR with flat RED, near-flat IR rejected");
  puts("PASS replay fall, cancellation, off-wrist, impact only, manual latch, "
       "PPG sinusoid, flatline");
}
