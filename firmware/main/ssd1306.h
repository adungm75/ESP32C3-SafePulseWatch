#pragma once
// One owner (display task). The host trace harness supplies the same write
// interface.
#include "ui.h"
#include <string.h>
static Frame frame, previous;
static bool init_panel(void) {
  // Page addressing, 1/64 multiplex, zero offset, start line 0.
  const uint8_t init[] = {0,    0xae, 0xd5, 0x80, 0xa8, 0x3f, 0xd3, 0,    0x40,
                          0x8d, 0x14, 0x20, 2,    0xa1, 0xc8, 0xda, 0x12, 0x81,
                          0x80, 0xd9, 0xf1, 0xdb, 0x40, 0xa4, 0xa6, 0x2e};
  return write_oled(init, sizeof init);
}
static bool flush(bool all) {
  for (int p = 0; p < 8; p++) {
    int l = 0, r = 127;
    if (!all) {
      while (l < 128 && previous[p][l] == frame[p][l])
        l++;
      if (l == 128)
        continue;
      while (r > l && previous[p][r] == frame[p][r])
        r--;
    }
    uint8_t pos[] = {0, 0xb0 + p, l & 15, 0x10 | (l >> 4)}, data[129] = {0x40};
    memcpy(data + 1, frame[p] + l, r - l + 1);
    if (!write_oled(pos, sizeof pos) || !write_oled(data, r - l + 2))
      return false;
    memcpy(previous[p] + l, frame[p] + l, r - l + 1);
  }
  return true;
}
