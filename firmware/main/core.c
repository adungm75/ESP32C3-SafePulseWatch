#include "core.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
static float dot(const float *a, const float *b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
void acceleration(Core *c, uint32_t t, const float *a) {
  float g = sqrtf(dot(a, a));
  Sample *s = &c->history[c->count++ % 128];
  s->t = t;
  s->wear = c->wear;
  memcpy(s->a, a, sizeof s->a);
  if (g < 0.45)
    c->low = t;
  // Separate walking cadence from the unfiltered fall path.
  if (!c->last_motion || t - c->last_motion > 80 || c->inhibit || g < 0.55f ||
      g > 1.95f) {
    c->gravity = g;
    c->smooth = 0;
    c->settle = t;
    c->cadence = 0;
    c->armed = false;
  } else {
    c->gravity += 0.023f * (g - c->gravity);
    c->smooth += 0.22f * (g - c->gravity - c->smooth);
    if (t - c->settle >= 600) {
      if (c->smooth < -.065f)
        c->armed = true;
      if (c->armed && c->smooth > .135f) {
        c->armed = false;
        unsigned dt = t - c->step;
        if (!c->cadence || dt > 1100 ||
            (c->cadence >= 2 &&
             (dt * 10 < c->interval * 6 || dt * 10 > c->interval * 15))) {
          c->cadence = 1;
          c->step = t;
        } else if (dt >= 300) {
          c->interval = dt;
          c->step = t;
          if (c->cadence < 3) {
            if (++c->cadence == 3)
              c->steps += 3;
          } else
            c->steps++;
        }
      }
    }
  }
  c->last_motion = t;
  if (!c->active && c->count > 60 && g > (c->threshold ? c->threshold : 2.7)) {
    Sample *old = &c->history[(c->count - 51) % 128];
    if (old->wear != 1 && t - old->t < 700) {
      c->active = true;
      c->impact = t;
      memcpy(c->before, old->a, sizeof c->before);
      memset(c->post, 0, sizeof c->post);
      c->activity = 0;
      c->quiet = 0;
    }
  }
  if (c->active && t - c->impact > 300) {
    for (int i = 0; i < 3; i++)
      c->post[i] += a[i];
    c->activity += fabsf(g - 1);
    c->quiet++;
    if (t - c->impact >= 1200) {
      float norm = sqrtf(dot(c->before, c->before) * dot(c->post, c->post));
      bool tilt = norm > 1 && dot(c->before, c->post) < 0.65 * norm;
      bool drop = c->low && c->impact - c->low < 700;
      bool calm = c->activity < 0.25 * c->quiet;
      if (c->quiet > 40 && ((tilt && (drop || calm)) || (drop && calm)) &&
          !c->fall) {
        c->fall = true;
        c->deadline = t + 10000;
      }
      c->active = false;
    }
  }
}
int buttons(Core *c, uint32_t t, bool sos, bool back) {
  if (t - c->lastPPG > 500) {
    c->wear = 0;
    c->quality = NULL;
    c->hr = c->oxygen = 255;
    c->contact = 0;
    c->n = 0;
  }
  if (!sos) {
    c->held = false;
    c->hold = 0;
  } else if (!c->hold)
    c->hold = t;
  else if (!c->held && t - c->hold >= 3000) {
    c->held = true;
    c->active = c->fall = false;
    return 2;
  }
  if (c->fall) {
    if (back) {
      if (!c->cancel)
        c->cancel = t;
      else if (t - c->cancel >= 40)
        c->fall = false;
    } else
      c->cancel = 0;
    if (c->fall && (int32_t)(t - c->deadline) >= 0) {
      c->fall = false;
      return 1;
    }
  } else
    c->cancel = 0;
  return 0;
}
// Remove linear drift from 8 s of four-sample averages at 25 Hz.
static float detrend(float *x) {
  float mean=0, slope=0;
  for (int k=0;k<200;k++) mean+=x[k];
  mean/=200;
  for (int k=0;k<200;k++) slope+=(x[k]-mean)*(k-99.5f);
  slope/=666650.f;
  for (int k=0;k<200;k++) x[k]-=mean+slope*(k-99.5f);
  return mean;
}
// Forward/reverse Butterworth sections, 25 Hz after decimation.
// Remove slow contact drift and fast noise, treating both channels alike.
static void bandpass(float *x) {
  for (int pass=0; pass<2; pass++) {
    float a=x[pass ? 199 : 0], b=a, h1=0, h2=0, l1=0, l2=0;
    for (int i=0;i<200;i++) {
      int k=pass ? 199-i : i;
      float h=.90687196f*(x[k]-2*a+b)+1.80505220f*h1-.82243563f*h2;
      float l=.14532388f*(h+2*h1+h2)+.67102909f*l1-.25232463f*l2;
      b=a; a=x[k]; h2=h1; h1=h; l2=l1; l1=l;
      x[k]=l;
    }
  }
}
// Cross-check a borderline autocorrelation peak against both optical channels.
// Require at least four distinct beats with consistent peak spacing.
static bool aligned_beats(const float *x, const float *y, float ar, float ai, int lag) {
  int first=-1, last=-1, intervals=0;
  for (int k=26; k<174; ++k) {
    if (y[k]<.45f*ai || y[k]<=y[k-1] || y[k]<y[k+1]) continue;
    if (last>=0 && k-last<6) continue;
    if (x[k]<.35f*ar) return false;
    if (last<0) first=k;
    else {
      if (abs((k-last)-lag) > .20f*lag+.5f) return false;
      ++intervals;
    }
    last=k;
  }
  return intervals>=3 && abs((last-first)-intervals*lag)<=.08f*lag*intervals;
}
// Check the spectral peak independently in both colours. The Goertzel
// recurrence needs two states and uses the existing 25 Hz filtered data.
static float power_at(const float *s, int n, int bpm) {
  float a=2*cosf(6.28318531f*bpm/1500.f), u=0, v=0;
  for(int j=0;j<n;j++) {
    float w=s[j]+a*u-v;
    v=u; u=w;
  }
  return 2*(u*u+v*v-a*u*v)/n;
}
static int peak_rate(const float *s,float energy) {
  float best=0;
  int rate=0;
  for(int bpm=45;bpm<=180;bpm+=3) {
    float p=power_at(s,150,bpm);
    if(p>best) { best=p; rate=bpm; }
  }
  if(best<.50f*energy || rate==45 || rate==180) return 0;
  int mid=rate;
  for(int bpm=mid-2;bpm<=mid+2;bpm++) {
    float p=power_at(s,150,bpm);
    if(p>best) { best=p; rate=bpm; }
  }
  // A burst in one half or a competing subharmonic is insufficient.
  if(rate>=90 && power_at(s,150,rate/2)>.30f*best) return 0;
  for(int h=0;h<150;h+=75) {
    float e=0;
    for(int j=h;j<h+75;j++) e+=s[j]*s[j];
    if(e<.15f*energy || power_at(s+h,75,rate)<.42f*e) return 0;
  }
  return rate;
}
static void recover_hr(Core *c,const float *x,const float *y,float xx,float yy,float xy) {
  if(xx<=0 || yy<=0 || xy<.72f*sqrtf(xx*yy)) return;
  int ir=peak_rate(y+25,yy);
  if(!ir || abs(ir-peak_rate(x+25,xx))>3) return;
  c->hr=ir;
  c->quality="HR ONLY";
  // Do not extrapolate SpO2 from a marginal waveform.
}
// Additional zero-phase high-pass only on the HR recovery path.
// Fourth-order Butterworth at 0.8 Hz, fs=25 Hz. Keep the original
// passband for slow pulses and oxygen estimation in the primary path.
static void reject_drift(float *x) {
  for(int pass=0;pass<2;pass++) {
    float a=x[pass?199:0], b=a, u=0,v=0,p=0,q=0;
    for(int i=0;i<200;i++) {
      int k=pass?199-i:i;
      float h=.76857235f*(x[k]-2*a+b)+1.65445076f*u-.6884648f*v;
      float f=h-2*u+v+1.82057164f*p-.85800097f*q;
      b=a; a=x[k]; v=u; u=h; q=p; p=f;
      x[k]=f;
    }
  }
}
static void retry_clean(Core *c,float *x,float *y,float rx,float iy) {
  reject_drift(x);
  reject_drift(y);
  float xx=0,yy=0,xy=0;
  for(int i=25;i<175;i++){
    xx+=x[i]*x[i]; yy+=y[i]*y[i]; xy+=x[i]*y[i];
  }
  if(sqrtf(yy/150)<.0003f*iy || sqrtf(xx/150)<.00015f*rx) {
    c->quality="LOW PULSE";
    return;
  }
  if(xy<.72f*sqrtf(xx*yy)) { c->quality="RED IR DIFFER"; return; }
  int ir=peak_rate(y+25,yy);
  if(ir && power_at(y+25,150,ir)<.70f*yy) ir=0;
  if(!ir) { c->quality="IR NOT STEADY"; return; }
  int red=peak_rate(x+25,xx);
  if(red && power_at(x+25,150,red)<.70f*xx) red=0;
  if(!red) { c->quality="RED NOT STEADY"; return; }
  if(abs(ir-red)>3) { c->quality="RATES DIFFER"; return; }
  c->hr=ir;
  c->quality="HR ONLY";
}
static void estimate(Core *c) {
  // Filtering is destructive. Preserve raw averages for overlapping retries.
  float x[200], y[200];
  memcpy(x,c->red,sizeof x);
  memcpy(y,c->ir,sizeof y);
  float rx=detrend(x), iy=detrend(y), xx=0, yy=0, xy=0;
  c->hr=c->oxygen=255;
  bandpass(x);
  bandpass(y);
  // Ignore transient edges. Use six central seconds for both channels.
  for(int k=25;k<175;k++){
    xx+=x[k]*x[k]; yy+=y[k]*y[k]; xy+=x[k]*y[k];
  }
  float ai=sqrtf(yy/150), ar=sqrtf(xx/150);
  c->correlation=xx>0 && yy>0 ? lroundf(100*xy/sqrtf(xx*yy)) : 0;
  c->rms=lroundf(ai);
  c->repeat=0;
  float scale=1;
  for(int k=38;k<162;k++) scale=fmaxf(scale,fabsf(y[k]));
  for(int k=0;k<124;k++) c->trace[k]=lroundf(12*y[k+38]/scale);
  if(ai < .0008f*iy) {
    c->quality="WEAK IR";
    if(ai>=.0003f*iy && ar>=.00015f*rx) {
      recover_hr(c,x,y,xx,yy,xy);
      if(c->hr==255) retry_clean(c,x,y,rx,iy);
    }
    return;
  }
  if(ai > .12f*iy) { c->quality="UNSTABLE IR"; return; }
  // Require a repeating IR waveform with a trough before its first peak.
  float ac[36]={0};
  for(int lag=1;lag<=35;lag++){
    float a=0,b=0,d=0;
    for(int k=25+lag;k<175;k++){
      a+=y[k]*y[k]; b+=y[k-lag]*y[k-lag]; d+=y[k]*y[k-lag];
    }
    if(a>0 && b>0) ac[lag]=d/sqrtf(a*b);
  }
  float trough=1, period=0;
  for(int k=1;k<=34;k++){
    trough=fminf(trough,ac[k]);
    if(k>=8 && ac[k]>ac[k-1] && ac[k]>=ac[k+1] && ac[k]>0)
      c->repeat=(unsigned)lroundf(100*fminf(1,ac[k]));
    if(k>=8 && trough<-.2f && ac[k]>ac[k-1] && ac[k]>=ac[k+1] &&
       (ac[k]>.70f || (ac[k]>.55f && xy>.85f*sqrtf(xx*yy) &&
                       aligned_beats(x,y,ar,ai,k)))){
      // A weak first peak followed by a much stronger peak at twice
      // the lag can halve the reported rate. Withhold ambiguous results.
      for (int j=8; j<k; ++j) {
        if (abs(2*j-k)<=1 && ac[j]>.35f && ac[j]>ac[j-1] && ac[j]>=ac[j+1]) {
          c->quality="DOUBLE PEAK";
          return;
        }
      }
      period=k+.5f*(ac[k-1]-ac[k+1])/(ac[k-1]-2*ac[k]+ac[k+1]);
      break;
    }
  }
  if(period<8.30f || period>33.5f) {
    c->quality="NO RHYTHM";
    if(period==0 && ar>=.00015f*rx) {
      recover_hr(c,x,y,xx,yy,xy);
      if(c->hr==255) retry_clean(c,x,y,rx,iy);
    } else c->quality=period==0 ? "RED TOO WEAK" : "RATE RANGE";
    return;
  }
  c->hr=lroundf(1500.f/period);
  if(ar<=0 || xy<=.8f*sqrtf(xx*yy)) { c->quality="CHECK RED"; return; }
  float o=110-25*ar*iy/(ai*rx);
  if(o<70 || o>100) { c->quality="O2 RANGE"; return; }
  c->oxygen=lroundf(o);
  c->quality="PPG / VALID";
}
void ppg_sample(Core *c, uint32_t t, uint32_t r, uint32_t i) {
  if (t - c->lastPPG > 40) {
    c->n = 0;
    c->quality = NULL;
    c->hr = c->oxygen = 255;
  }
  c->lastPPG = t;
  // Hysteresis only after contact is established. Reject clipping or true dropouts.
  bool tracking = c->wear == 2 && c->contact >= 48;
  bool usable = i > (tracking ? 17000u : 20000u) &&
                r > (tracking ? 1700u : 2000u) && i < 260000 && r < 260000;
  if (usable) {
    if (c->contact < 50)
      c->contact++;
  } else if (c->contact > -50)
    c->contact--;
  if (c->contact == 50)
    c->wear = 2;
  if (c->contact == -50)
    c->wear = 1;
  // Skip at most two bad samples per analysis step. Never put clipped
  // values in the filter, or splice across sustained loss of contact.
  if (!usable && tracking && c->contact >= 48 && c->skipped < 2) {
    ++c->skipped;
    return;
  }
  if (!usable || c->wear != 2 || c->contact < 48) {
    c->n = 0;
    c->quality = NULL;
    c->hr = c->oxygen = 255;
    return;
  }
  if (!c->n) c->skipped=0;
  int k=c->n/4;
  if (!(c->n%4)) c->red[k]=c->ir[k]=0;
  c->red[k]+=r*.25f;
  c->ir[k]+=i*.25f;
  if (++c->n==800) {
    estimate(c);
    c->skipped=0;
    if (c->hr == 255 || c->oxygen == 255) {
      // Retain six seconds at 25 Hz. Retry after 200 new 100 Hz samples.
      memmove(c->red,c->red+50,150*sizeof(float));
      memmove(c->ir,c->ir+50,150*sizeof(float));
      c->n=600;
    } else c->n=0;
  }
}
