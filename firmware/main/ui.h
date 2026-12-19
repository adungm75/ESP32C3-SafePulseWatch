#pragma once
#include <stdbool.h>
#include <stdint.h>
enum {
  HOME,
  HEALTH,
  ACTIVITY,
  LINK,
  RAW,
  WAVE,
  PAGES,
  CONFIG,
  COUNTDOWN,
  ALERT,
  BORDER,
  CHECKER,
  INVERSE
};
typedef struct {
  unsigned page, steps, seconds, key;
  unsigned rms, repeat, red_drive, ir_drive;
  int correlation;
  int8_t trace[124];
  uint8_t hr, oxygen, wear, battery;
  bool imu, synced, wifi, ble, advertising, pending, measuring, awake;
  unsigned wifi_reason, red, ir, samples, holding;
  bool storage_error, queue_full, ram_full, dropped;
  bool subscribed, saved;
  const char *probe, *quality;
  bool clock_ack, connecting;
  char clock[6], date[11];
} View;
typedef uint8_t Frame[8][128];
_Static_assert(sizeof(Frame) == 1024, "SSD1306 128x64");
void render(Frame f, const View *v);
void screen_start(void);
void screen_submit(const View *v);
void link_status(View *v);
