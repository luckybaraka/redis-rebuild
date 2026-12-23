#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "buffer.h"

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

// A request body is a list of strings, like argv:
//
//   +------+-----+------+-----+------+---
//   | nstr | len | str1 | len | str2 | ...
//   +------+-----+------+-----+------+---
//      4B    4B           4B
//
// Length-prefixed rather than delimited, so keys and values can hold any
// bytes.
const size_t kMaxArgs = 200 * 1000;

// Parse a request body into cmd. Returns -1 if it is truncated, has
// trailing bytes, or has more than kMaxArgs items.
int32_t parse_request(const uint8_t *data, size_t size, std::vector<std::string> &cmd);

// Append the request body for cmd to out.
void encode_request(const std::vector<std::string> &cmd, std::string &out);

// A response body is a 4-byte status followed by the data.
//
//   +--------+---------+
//   | status | data... |
//   +--------+---------+
//      4B
enum : uint32_t {
    RES_OK = 0,
    RES_ERR = 1,  // data holds an error message
    RES_NX = 2,   // key not found
};

// Build a response frame directly in out, so reply data is copied once.
// begin_response reserves the frame length, writes the status and returns
// where the frame starts. Append the data, then call end_response to fill
// in the length.
size_t begin_response(Buffer &out, uint32_t status);
void end_response(Buffer &out, size_t start);

// Split a response body into its status and data. Returns -1 if it is
// shorter than the status field.
int32_t parse_response(const std::string &body, uint32_t &status, std::string &data);
