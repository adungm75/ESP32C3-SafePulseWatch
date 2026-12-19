#include "core.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
static unsigned seed=497;
static float r(void){seed=1664525*seed+1013904223;return ((int)(seed>>12)-524288)/524288.f;}
int main(void) {
 for(int mode=0;mode<6;mode++){
 if(mode==5)seed=497;
 int correct=0, wrong=0, invalid=0;
 for(int test=0;test<(mode==5?900:300);test++) {
  Core c={.wear=2,.contact=50};
  int bpm=55+test%86;
  double offset=3.14159*r();
  for(int i=0;i<800;i++){
    double a=2*3.14159265*bpm*i/6000.;
    double depth=mode==1 ? .8 : 0;
    if(mode==5) depth=.5+.48*(test%13)/12.;
    double w=sin(a+offset)*(1+depth*cos(a*.5+offset/2));
    if(mode==2) w+=.8*r();
    if(mode==3) w=r();
    if(mode==4) w=0;
    ppg_sample(&c,i*10,88613+464*w+(mode==4?700*r():0),114371+1000*w+(mode==4?1200*r():0));
  }
  if(c.hr==255)invalid++;
  else if((mode<=2 || mode==5) && abs(c.hr-bpm)<=2)correct++;
  else wrong++;
 }
 printf("%s: within 2 bpm=%d, other readings=%d, rejected=%d\n",((char*[]){"sine","modulation","shared noise on sine","shared random","independent random","varying depth"})[mode],correct,wrong,invalid);
 if(wrong || (mode<=2 && correct!=300) || (mode==5 && correct<650)) return 1;
 }
}
