#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { SDA = 4, SCL = 5, SOS = 6, PIN_CANCEL = 7, MOTOR = 3, BEEP = 10 };
void board_init(void);
bool motion(float xyz[3]);
void optical_start(void);
// MAX30102 SPO2_CONFIG 0x27: 100 Hz, no FIFO averaging.
enum { PPG_SAMPLE_MS = 10 };
int optical(uint32_t red[4], uint32_t ir[4], unsigned *fifo_depth);
bool pressed(int pin);
void alarm_set(bool on);
bool optical_drive(unsigned red, unsigned ir);
