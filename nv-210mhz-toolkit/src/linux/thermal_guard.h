#ifndef THERMAL_GUARD_H
#define THERMAL_GUARD_H
#include <stdint.h>

/* Windows policy only. Failed queries do not count as cool samples. */
static inline int guard_triggered(int *streak, uint32_t temp) {
    if (temp == UINT32_MAX) return 0;
    if (temp < 87u) *streak = 0;
    else if (*streak < 5) ++*streak;
    return *streak >= 5;
}
#endif
