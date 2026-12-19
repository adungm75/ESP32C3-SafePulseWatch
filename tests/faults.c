#include "core.h"
#include "policy.h"
#include "settings.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
  Job j = {0};
  assert(!may_delegate(j, true));
  assert(remote_result(&j, false) == 2);
  assert(!may_delegate(j, true));
  commit_ack(&j, 1);
  assert(!may_delegate(j, false));
  for (int i = 0; i < 30; i++)
    assert(remote_result(&j, false) <= 256);
  assert(may_delegate(j, true));
  j.state = 2;
  assert(!may_delegate(j, true));
  commit_ack(&j, 2);
  assert(done(j));
  Job direct = {0};
  remote_result(&direct, true);
  assert(!done(direct));
  commit_ack(&direct, 1);
  assert(done(direct));
  Core c = {.wear = 2, .hr = 80, .oxygen = 98};
  buttons(&c, 600, false, false);
  assert(c.hr == 255 && c.oxygen == 255 && !c.wear);
  assert(valid_config(DEFAULT_CONFIG));
  assert(!valid_config(((Settings){179, 30, 15})));
  assert(!valid_config(((Settings){270, 3601, 15})));
  assert(!valid_config(((Settings){270, 30, 4})));
  puts("PASS failed remote, BLE loss, backoff cap, direct success, PPG loss, "
       "bounds");
}
