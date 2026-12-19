#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
  uint16_t impact, period;
  uint8_t timeout;
} Settings;
#define DEFAULT_CONFIG ((Settings){270, 30, 15})
static inline bool valid_config(Settings x) {
  return x.impact >= 180 && x.impact <= 700 && x.period >= 10 &&
         x.period <= 3600 && x.timeout >= 5 && x.timeout <= 120;
}
Settings get_settings(void);
bool measure_now(void);
void sos_lock(bool);
void queue_busy(bool);
bool pairing(void);
