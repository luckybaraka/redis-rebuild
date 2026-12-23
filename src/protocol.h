#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

// Wire format: a 4-byte little-endian length followed by that many bytes.
//
//   +-----+------+-----+------+---
//   | len | msg1 | len | msg2 | ...
//   +-----+------+-----+------+---
//
const size_t kMaxMsg = 32 << 20;  // 32 MiB
const size_t kHeaderSize = 4;

// Explicit byte shuffling so the format does not depend on the host's
// endianness.
inline void put_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xff);
    dst[1] = (uint8_t)((v >> 8) & 0xff);
    dst[2] = (uint8_t)((v >> 16) & 0xff);
    dst[3] = (uint8_t)((v >> 24) & 0xff);
}

inline uint32_t get_u32_le(const uint8_t *src) {
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8) | ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

// Send one frame. Returns -1 if len exceeds kMaxMsg or the write fails.
int32_t send_frame(int fd, const char *data, size_t len);

// Receive one frame into out. Returns -1 on EOF, error or an oversized
// length. On a clean EOF before the header errno is 0.
int32_t recv_frame(int fd, std::string &out);
