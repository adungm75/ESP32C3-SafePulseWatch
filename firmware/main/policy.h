#pragma once
#include "radio.h"
#include <string.h>
// Keep one in-flight HTTPS transaction. Rotate completed or stalled heads.
static inline void rotate(Store *d) {
  Job j = d->jobs[0];
  memmove(d->jobs, d->jobs + 1, (d->count - 1) * sizeof(Job));
  d->jobs[d->count - 1] = j;
}
static inline bool done(Job j) {
  return j.ack && (j.state == 1 || j.state == 3);
}
static inline void commit_ack(Job *j, uint8_t code) {
  if (code == 1)
    j->ack = 1;
  if (code == 2 && j->state == 2)
    j->state = 3;
}
static inline unsigned remote_result(Job *j, bool success) {
  if (success) {
    j->state = 1;
    return 0;
  }
  if (j->attempts < 8)
    j->attempts++;
  return 1u << j->attempts;
}
static inline bool may_delegate(Job j, bool connected) {
  return !j.state && j.attempts && j.ack && connected;
}
// Select independently of the HTTPS head. Retry other outstanding IDs too.
static inline Job *phone_job(Store *d, uint64_t preferred, unsigned *cursor) {
  for (unsigned i=0; i<d->count; ++i)
    if (!d->jobs[i].ack && d->jobs[i].e.id == preferred)
      return &d->jobs[i];
  for (unsigned i=0; i<d->count; ++i) {
    unsigned k = (*cursor)++ % d->count;
    if (!d->jobs[k].ack) return &d->jobs[k];
  }
  return NULL;
}

// A rotation is a scheduling decision, not a change to durable data.
static inline bool same_store(const Store *a, const Store *b) {
  if (a->count != b->count || a->day != b->day || a->steps != b->steps)
    return false;
  if (!a->count) return true;
  unsigned start = 0;
  while (start < b->count && b->jobs[start].e.id != a->jobs[0].e.id) ++start;
  if (start == b->count) return false;
  for (unsigned i = 0; i < a->count; ++i)
    if (memcmp(&a->jobs[i], &b->jobs[(start+i)%b->count], sizeof(Job)))
      return false;
  return true;
}

static inline bool pending_ack(const Store *d, uint64_t id, uint8_t code) {
  if (!id || code < 1 || code > 3) return false;
  for (unsigned i = 0; i < d->count; ++i)
    if (d->jobs[i].e.id == id)
      return code == 1 || d->jobs[i].state == 2 || (code == 3 && i == 0);
  return false;
}

static inline void remove_job(Store *d, unsigned k) {
  --d->count;
  memmove(&d->jobs[k], &d->jobs[k+1], (d->count-k)*sizeof(Job));
  d->jobs[d->count] = (Job){0};
}
