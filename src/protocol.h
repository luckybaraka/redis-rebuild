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
const size_t kMaxMsg = 4096;
const size_t kHeaderSize = 4;

// Send one frame. Returns -1 if len exceeds kMaxMsg or the write fails.
int32_t send_frame(int fd, const char *data, size_t len);

// Receive one frame into out. Returns -1 on EOF, error or an oversized
// length. On a clean EOF before the header errno is 0.
int32_t recv_frame(int fd, std::string &out);
