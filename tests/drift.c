#include "core.h"
#include <math.h>
#include <assert.h>
#include <stdio.h>
int main(void) {
  int passed=0;
  for(int bpm=60;bpm<=120;bpm+=15) {
    Core c={0};
    for(int i=0;i<849;i++) {
      double t=6.283185307*i/100;
      double signal=450*sin(t*bpm/60)+1800*sin(.23*t)+180*sin(8*t);
      ppg_sample(&c,i*10,50000+.3*signal,102793+signal);
    }
    printf("fixture %d: %s\n",bpm,c.quality);
    passed+=c.hr>=bpm-2 && c.hr<=bpm+2;
  }
  Core noise={0};
  unsigned seed=37;
  for(int i=0;i<849;i++) {
    seed=seed*1664525u+1013904223u;
    ppg_sample(&noise,i*10,50000,100000+(seed>>20));
  }
  assert(noise.hr==255 && noise.oxygen==255);
  printf("pass %d/5, noise rejected\n",passed);
  return passed!=5;
}
