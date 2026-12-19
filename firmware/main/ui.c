#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
// Columns, bit 0 at top. Integer scaling keeps edges sharp.
static const char keys[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ :-/%+.";
static const uint8_t glyph[][5] = {{62, 81, 73, 69, 62},
                                   {0, 66, 127, 64, 0},
                                   {98, 81, 73, 73, 70},
                                   {34, 65, 73, 73, 54},
                                   {24, 20, 18, 127, 16},
                                   {39, 69, 69, 69, 57},
                                   {60, 74, 73, 73, 48},
                                   {1, 113, 9, 5, 3},
                                   {54, 73, 73, 73, 54},
                                   {6, 73, 73, 41, 30},
                                   {126, 9, 9, 9, 126},
                                   {127, 73, 73, 73, 54},
                                   {62, 65, 65, 65, 34},
                                   {127, 65, 65, 34, 28},
                                   {127, 73, 73, 73, 65},
                                   {127, 9, 9, 9, 1},
                                   {62, 65, 73, 73, 122},
                                   {127, 8, 8, 8, 127},
                                   {65, 65, 127, 65, 65},
                                   {32, 64, 65, 63, 1},
                                   {127, 8, 20, 34, 65},
                                   {127, 64, 64, 64, 64},
                                   {127, 2, 12, 2, 127},
                                   {127, 4, 8, 16, 127},
                                   {62, 65, 65, 65, 62},
                                   {127, 9, 9, 9, 6},
                                   {62, 65, 81, 33, 94},
                                   {127, 9, 25, 41, 70},
                                   {38, 73, 73, 73, 50},
                                   {1, 1, 127, 1, 1},
                                   {63, 64, 64, 64, 63},
                                   {31, 32, 64, 32, 31},
                                   {63, 64, 56, 64, 63},
                                   {99, 20, 8, 20, 99},
                                   {7, 8, 112, 8, 7},
                                   {97, 81, 73, 69, 67},
                                   {0},
                                   {0, 0, 36, 0, 0},
                                   {8, 8, 8, 8, 8},
                                   {32, 16, 8, 4, 2},
                                   {99, 19, 8, 100, 99},
                                   {8, 8, 62, 8, 8},
                                   {0, 96, 96, 0, 0}};
_Static_assert(sizeof keys - 1 == sizeof glyph / 5, "font");
static void pix(Frame f, int x, int y) {
#ifdef HOST_UI
  assert((unsigned)x < 128 && (unsigned)y < 64);
#endif
  if ((unsigned)x < 128 && (unsigned)y < 64)
    f[y >> 3][x] |= 1u << (y & 7);
}
static void bar(Frame f, int x, int y, int w, int h) {
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++)
      pix(f, x + i, y + j);
}
static void text(Frame f, int x, int y, int z, const char *s) {
  for (; *s; s++, x += 6 * z) {
    const char *p = strchr(keys, *s);
#ifdef HOST_UI
    assert(p && x >= 0 && x + 5 * z <= 128 && y + 7 * z <= 64);
#endif
    if (!p)
      continue;
    for (int i = 0; i < 5; i++)
      for (int j = 0; j < 7; j++)
        if (glyph[p - keys][i] & (1 << j))
          bar(f, x + i * z, y + j * z, z, z);
  }
}
static void center(Frame f, int y, int z, const char *s) {
  int w = 6 * (int)strlen(s) - 1;
  while (z > 1 && z * w > 126)
    z--;
  text(f, (128 - w * z) / 2, y, z, s);
}
static void header(Frame f, const char *s) {
  center(f, 2, 1, s);
  bar(f, 1, 12, 126, 1);
}
static void status(Frame f, const View *v) {
  // Wi-Fi arcs and BLE rune. Slash means inactive.
  static const char *icons[] = {"...#####...", "..#.....#..", ".#..###..#.",
                                "...#...#...", "..#..#..#..", "....#.#....",
                                ".....#....."};
  for (int y = 0; y < 7; y++)
    for (int x = 0; x < 11; x++)
      if (icons[y][x] == '#')
        pix(f, x + 2, y + 2);
  for (int k = 0; k <= 2; k++) {
    pix(f, 21 + k, 1 + k);
    pix(f, 21 + k, 9 - k);
    pix(f, 21 + k, 5 - k);
    pix(f, 21 + k, 5 + k);
    pix(f, 21 - k, 5 - k);
    pix(f, 21 - k, 5 + k);
  }
  bar(f, 21, 1, 1, 9);
  for (int i = 0; i < 9; i++) {
    if (!v->wifi)
      pix(f, 3 + i, 9 - i);
    if (!v->ble)
      pix(f, 17 + i, 9 - i);
  }
  bar(f, 109, 1, 15, 1);
  bar(f, 109, 9, 15, 1);
  bar(f, 109, 2, 1, 7);
  bar(f, 123, 2, 1, 7);
  bar(f, 124, 4, 2, 3);
  char b[8] = "--";
  if (v->battery <= 100) {
    snprintf(b, sizeof b, "%u%%", v->battery);
    bar(f, 111, 3, v->battery * 11 / 100, 5);
  }
  text(f, 106 - 6 * strlen(b), 2, 1, b);
  center(f, 2, 1, v->pending ? "SOS" : "C3");
}
void render(Frame f, const View *v) {
  memset(f, 0, sizeof(Frame));
  char b[36], h[6] = "--", o[6] = "--", steps[14] = "--";
  if (v->imu)
    snprintf(steps, sizeof steps, "%u", v->steps);
  if (v->wear == 2 && v->hr != 255)
    snprintf(h, sizeof h, "%u", v->hr);
  if (v->wear == 2 && v->oxygen <= 100)
    snprintf(o, sizeof o, "%u", v->oxygen);
  char wifi[32]="WIFI / OFFLINE";
  if(v->wifi) strcpy(wifi,"WIFI / CONNECTED");
  else if(v->wifi_reason) snprintf(wifi,sizeof wifi,"WIFI / ERR %u",v->wifi_reason);
  else if(v->connecting) strcpy(wifi,"WIFI / CONNECTING");
  if(v->clock_ack && (v->page<PAGES || (v->page==CONFIG && !v->key))){
    header(f,"TIME SYNCED");
    center(f,18,4,v->clock);
    center(f,53,1,v->date);
    return;
  }
  if (v->holding && v->page < PAGES) {
    header(f,"HOLD FOR SOS");
    snprintf(b,sizeof b,"%uS",v->holding);
    center(f,17,4,b);
    center(f,55,1,"RELEASE TO STOP");
    return;
  }
  switch (v->page) {
  case HOME:
    status(f, v);
    center(f, 15, 4, v->synced ? v->clock : "--:--");
    center(f, 46, 1, v->synced ? v->date : "--/--/----");
    snprintf(b, sizeof b, "%s STEPS", steps);
    center(f, 56, 1, b);
    break;
  case WAVE:
    snprintf(b,sizeof b,"V4 IR 5S CORR %d",v->correlation);
    header(f,v->quality ? b : "V4 IR WAVE / 5S");
    if (!v->quality) {
      snprintf(b,sizeof b,"%u / 800",v->samples);
      center(f,26,1,v->wear==2 ? b : "CHECK CONTACT");
      break;
    }
    for(int i=0;i<124;i++) {
      int y=27-v->trace[i], last=i ? 27-v->trace[i-1] : y;
      bar(f,2+i,last<y ? last:y,1,1+(last<y ? y-last:last-y));
    }
    snprintf(b,sizeof b,"RMS%u REP%u",v->rms,v->repeat);
    center(f,43,1,b);
    center(f,55,1,v->quality);
    break;
  case RAW:
    snprintf(b,sizeof b,"V4 LED R%u IR%u",v->red_drive,v->ir_drive);
    header(f,b);
    snprintf(b,sizeof b,"RED %u",v->red);
    center(f,15,1,v->wear ? b : "RED --");
    snprintf(b,sizeof b,"IR  %u",v->ir);
    center(f,26,1,v->wear ? b : "IR --");
    snprintf(b,sizeof b,"%u / 800",v->samples);
    if (v->quality && v->samples>=600 && (v->hr==255 || v->oxygen==255))
      snprintf(b,sizeof b,"RETRY %u / 200",v->samples-600);
    if (v->samples==800) strcpy(b,"800 / 800");
    if (v->quality && v->hr!=255 && v->oxygen<=100 && (v->samples==0 || v->samples==800))
      snprintf(b,sizeof b,"800/800 %uBPM %u%%",v->hr,v->oxygen);
    center(f,38,1,!v->wear ? "NO DATA" : v->ir>=260000 || v->red>=260000 ?
      "SATURATED" : v->wear==1 ? "LOW CONTACT" : b);
    if (v->quality && v->hr!=255 && v->oxygen==255) {
      snprintf(b,sizeof b,"%u BPM %s",v->hr,v->quality);
      center(f,55,1,v->probe ? v->probe : b);
    } else center(f,55,1,v->probe ? v->probe : v->quality ? v->quality : "FN 2S / TEST BLE");
    break;
  case HEALTH:
    header(f, "HEALTH");
    snprintf(b, sizeof b, "%s BPM", h);
    center(f, 16, 2, b);
    snprintf(b, sizeof b, "SPO2 %s%%", o);
    center(f, 34, 2, b);
    center(f, 55, 1,
           v->wear && (v->red>=260000 || v->ir>=260000) ? "PPG / SATURATED"
           : v->wear == 1   ? "PPG / OFF WRIST"
           : v->wear != 2 ? "PPG / NO SIGNAL"
           : v->quality ? v->quality
           : v->hr != 255 ? "PPG / VALID"
           : v->measuring ? "PPG / READING"
                          : "PPG / LOW");
    break;
  case ACTIVITY:
    header(f, v->synced ? "TODAY" : "ACTIVITY");
    center(f, 18, 4, steps);
    center(f, 53, 1, v->imu ? "STEPS" : "IMU OFFLINE");
    break;
  case LINK:
    header(f, "CONNECTION");
    center(f, 17, 1, wifi);
    center(f, 29, 1,
           v->ble           ? "BLE / SECURE"
           : v->advertising ? "BLE / READY"
                            : "BLE / IDLE");
    center(f, 41, 1, v->synced ? "TIME / UTC+7" : "TIME / NOT SYNCED");
    center(f, 55, 1, v->ram_full ? "SOS RAM FULL" :
           v->queue_full ? "SOS QUEUE FULL" :
           v->storage_error ? "STORAGE ERROR" : v->pending ? "SOS PENDING" : "HOLD FN 3S / SETUP");
    break;
  case CONFIG:
    header(f, "WIFI + BLE SETUP");
    if (v->key) {
      snprintf(b, sizeof b, "%06u", v->key - 1);
      center(f, 20, 3, b);
      center(f, 52, 1, "BLE PASSKEY");
    } else {
      center(f, 18, 1, v->ble ? "BLE SECURE" : "PAIR SAFEPULSE");
      center(f, 31, 1, wifi);
      snprintf(b, sizeof b, "SETUP / %u S", v->seconds);
      center(f, 49, 1, b);
    }
    break;
  case COUNTDOWN:
    header(f, "FALL DETECTED");
    snprintf(b, sizeof b, "%uS", v->seconds);
    center(f, 17, 4, b);
    center(f, 54, 1, "PRESS FN TO CANCEL");
    break;
  case ALERT:
    header(f, "SAFEPULSE");
    center(f, 17, 4, "SOS");
    center(f, 54, 1, v->dropped ? "SOS NOT QUEUED" : v->saved ? "PHONE SAVED" :
      v->queue_full ? "SOS QUEUE FULL" : v->storage_error ? "RAM ONLY" :
      !v->ble ? "NO BLE LINK" : !v->subscribed ? "NO SOS SUB" : "WAIT PHONE ACK");
    break;
  case BORDER:
    bar(f, 0, 0, 128, 1);
    bar(f, 0, 63, 128, 1);
    bar(f, 0, 0, 1, 64);
    bar(f, 127, 0, 1, 64);
    for (int i = 0; i < 4; i++)
      bar(f, (i & 1) ? 119 : 3, (i & 2) ? 55 : 3, 6, 6);
    center(f, 25, 2, "128X64");
    break;
  case CHECKER:
  case INVERSE:
    for (int x = 0; x < 128; x++)
      for (int y = 0; y < 64; y++)
        if (((x + y) & 1) == (v->page == INVERSE))
          pix(f, x, y);
    break;
  }
}
