#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct __attribute__((packed)) {
  uint8_t ver, kind;
  uint64_t id;
  uint32_t epoch;
  uint8_t battery, hr, o2;
} Event;
_Static_assert(sizeof(Event) == 17, "wire");
typedef struct {
  Event e;
  uint8_t state, ack, attempts;
} Job;
typedef struct {
  uint32_t steps, day;
  unsigned count;
  Job jobs[16];
} Store;
void transport_init(void);
void transport_tick(Store *);
void publish_sample(uint8_t wear, uint8_t hr, uint8_t oxygen, uint32_t steps);
void setup_window(void);

void phone_test(void);
void track_alert(uint64_t id);
