#pragma once

#include <stddef.h>
#include <stdint.h>

// Print the failing call with errno and exit.
[[noreturn]] void die(const char *what);

// Read exactly n bytes. Returns 0 on success, -1 on error or if the peer
// closes before n bytes arrive. On EOF errno is left at 0.
int32_t read_full(int fd, char *buf, size_t n);

// Write exactly n bytes. Returns 0 on success, -1 on error.
int32_t write_all(int fd, const char *buf, size_t n);

// Switch fd to non-blocking mode. Reads and writes then return EAGAIN
// instead of waiting.
void fd_set_nonblocking(int fd);
