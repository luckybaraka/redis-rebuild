#pragma once

#include <stdint.h>
#include <time.h>

// Milliseconds on the monotonic clock. Unlike wall-clock time it never
// jumps when the system time is changed, so it is what timeouts should be
// measured with. poll() uses the same clock for its timeout.
inline uint64_t monotonic_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
