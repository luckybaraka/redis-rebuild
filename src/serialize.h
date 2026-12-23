#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "buffer.h"

// Reply values are tag-length-value encoded, little-endian:
//
//   nil     | tag |
//   error   | tag | code (4B) | len (4B) | message |
//   string  | tag | len (4B) | bytes |
//   integer | tag | int64 (8B) |
//   double  | tag | IEEE 754 bits (8B) |
//   array   | tag | count (4B) | value | value | ...
//
// Arrays hold any values, including other arrays.
enum : uint8_t {
    TAG_NIL = 0,
    TAG_ERR = 1,
    TAG_STR = 2,
    TAG_INT = 3,
    TAG_DBL = 4,
    TAG_ARR = 5,
};

enum : uint32_t {
    ERR_UNKNOWN = 1,  // unknown command
    ERR_TOO_BIG = 2,  // reply would exceed the message limit
    ERR_BAD_ARG = 3,  // wrong number or kind of arguments
    ERR_BAD_TYP = 4,  // command used on a key holding the wrong type
};

void out_nil(Buffer &out);
void out_str(Buffer &out, const char *data, size_t len);
void out_str(Buffer &out, const std::string &s);
void out_int(Buffer &out, int64_t v);
void out_dbl(Buffer &out, double v);
void out_err(Buffer &out, uint32_t code, const std::string &msg);
// Start an array of n values. The caller writes the n values next.
void out_arr(Buffer &out, uint32_t n);
// For arrays whose length is only known at the end: out_begin_arr writes
// a placeholder count and returns its position, out_end_arr fills it in.
size_t out_begin_arr(Buffer &out);
void out_end_arr(Buffer &out, size_t pos, uint32_t n);

// A decoded value. Which fields are meaningful depends on tag.
struct Value {
    uint8_t tag = TAG_NIL;
    int64_t num = 0;           // TAG_INT
    double dbl = 0;            // TAG_DBL
    uint32_t code = 0;         // TAG_ERR
    std::string str;           // TAG_STR, or the TAG_ERR message
    std::vector<Value> items;  // TAG_ARR
};

// Nesting deeper than this is rejected, so a hostile reply cannot blow
// the stack of the decoder.
const size_t kMaxDepth = 64;

// Decode exactly one value spanning all of data. Returns -1 if it is
// truncated, has trailing bytes, an unknown tag or nests too deep.
int32_t parse_value(const uint8_t *data, size_t size, Value &out);
