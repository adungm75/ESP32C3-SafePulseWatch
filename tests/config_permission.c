#include "access_policy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
  assert(config_permission(7,true,false,false,false)==0);
  assert(config_permission(7,true,false,true,false)==0);
  assert(config_permission(7,false,false,false,true)==130);
  assert(config_permission(7,true,true,false,true)==131);
  assert(config_permission(9,true,false,false,true)==0);
  assert(config_permission(9,true,false,false,false)==132);
  assert(config_permission(9,true,false,true,true)==135);
  assert(config_permission(9,true,true,false,true)==131);
  assert(config_permission(9,false,false,false,true)==130);
  puts("PASS config permissions: clock, device trust, alert, setup, transfer");
}
