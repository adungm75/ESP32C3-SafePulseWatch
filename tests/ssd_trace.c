#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static Frame ram;
static int page, col, count;
static bool write_oled(const uint8_t *b, size_t n) {
  if (!count++) {
    assert(n >= 12 && b[0] == 0 && b[1] == 0xae && b[4] == 0xa8 && b[5] == 63 &&
           b[6] == 0xd3 && b[7] == 0 && b[8] == 0x40);
    bool mode = false;
    for (size_t i = 0; i + 1 < n; i++)
      if (b[i] == 0x20 && b[i + 1] == 2)
        mode = true;
    assert(mode);
    return true;
  }
  if (b[0] == 0) {
    assert(n == 4 && b[1] >= 0xb0 && b[1] <= 0xb7);
    page = b[1] - 0xb0;
    col = b[2] + 16 * (b[3] & 15);
  } else {
    assert(b[0] == 0x40 && n > 1 && col + n - 1 <= 128);
    memcpy(ram[page] + col, b + 1, n - 1);
  }
  return true;
}
#include "ssd1306.h"
int main(void) {
  assert(init_panel());
  View v = {.page = CHECKER};
  render(frame, &v);
  assert(flush(true) && count == 17 && !memcmp(ram, frame, 1024));
  assert(flush(false) && count == 17);
  frame[7][127] ^= 128;
  assert(flush(false) && count == 19 && page == 7 && col == 127 &&
         !memcmp(ram, frame, 1024));
  puts("PASS SSD1306 command trace: 8 pages, idle 0 writes, last pixel "
       "(127,63)");
}
