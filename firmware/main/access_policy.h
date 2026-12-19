#pragma once
#include <stdbool.h>
// Only live activity blocks configuration. The persistent queue may itself
// need Wi-Fi credentials before it can drain.
static inline int config_permission(unsigned op, bool trusted, bool active,
                                    bool transferring, bool setup) {
  if (!trusted)
    return 130;
  if (active)
    return 131;
  if (op >= 8 && transferring)
    return 135;
  if (op >= 8 && !setup)
    return 132;
  return 0;
}
