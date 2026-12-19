#include "policy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
  Store d = {.count = 2};
  d.jobs[0].e.id = 1;
  d.jobs[1].e.id = 2;
  unsigned cursor = 0;
  assert(phone_job(&d, 2, &cursor) == &d.jobs[1]);
  assert(d.jobs[0].e.id == 1);
  d.jobs[0].ack = 1;
  assert(phone_job(&d, 0, &cursor) == &d.jobs[1]);
  d.jobs[1].ack = 1;
  assert(!phone_job(&d, 0, &cursor));
  d.jobs[0].ack = d.jobs[1].ack = 0;
  d.jobs[0].state = 1;
  assert(!done(d.jobs[0]));
  rotate(&d);
  assert(d.jobs[0].e.id == 2);
  Job *j = d.jobs;
  commit_ack(j, 1);
  commit_ack(j, 2);
  assert(!done(*j));
  j->state = 2;
  Store reboot;
  memcpy(&reboot, &d, sizeof d);
  j = reboot.jobs;
  commit_ack(j, 3);
  assert(!done(*j));
  commit_ack(j, 2);
  commit_ack(j, 2);
  assert(done(*j));
  commit_ack(j + 1, 1);
  assert(done(j[1]));
  puts(
      "PASS lost ACK rotation, ownership, RAM snapshot restore, duplicate ACK");
}
