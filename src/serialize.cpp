#include "serialize.h"

#include <assert.h>
#include <string.h>

#include "protocol.h"

static void append_u8(Buffer &out, uint8_t v) {
    out.append(&v, 1);
}

static void append_u32(Buffer &out, uint32_t v) {
    uint8_t bytes[4];
    put_u32_le(bytes, v);
    out.append(bytes, 4);
}

static void append_u64(Buffer &out, uint64_t v) {
    uint8_t bytes[8];
    put_u32_le(bytes, (uint32_t)v);
    put_u32_le(bytes + 4, (uint32_t)(v >> 32));
    out.append(bytes, 8);
}

void out_nil(Buffer &out) {
    append_u8(out, TAG_NIL);
}

void out_str(Buffer &out, const char *data, size_t len) {
    append_u8(out, TAG_STR);
    append_u32(out, (uint32_t)len);
    out.append((const uint8_t *)data, len);
}

void out_str(Buffer &out, const std::string &s) {
    out_str(out, s.data(), s.size());
}

void out_int(Buffer &out, int64_t v) {
    append_u8(out, TAG_INT);
    append_u64(out, (uint64_t)v);
}

void out_dbl(Buffer &out, double v) {
    uint64_t bits;
    memcpy(&bits, &v, 8);
    append_u8(out, TAG_DBL);
    append_u64(out, bits);
}

void out_err(Buffer &out, uint32_t code, const std::string &msg) {
    append_u8(out, TAG_ERR);
    append_u32(out, code);
    append_u32(out, (uint32_t)msg.size());
    out.append((const uint8_t *)msg.data(), msg.size());
}

void out_arr(Buffer &out, uint32_t n) {
    append_u8(out, TAG_ARR);
    append_u32(out, n);
}

size_t out_begin_arr(Buffer &out) {
    append_u8(out, TAG_ARR);
    size_t pos = out.size();
    append_u32(out, 0);
    return pos;
}

void out_end_arr(Buffer &out, size_t pos, uint32_t n) {
    assert(out.data()[pos - 1] == TAG_ARR);
    put_u32_le(out.data() + pos, n);
}

// Decoding. cur moves forward through [cur, end) as values are read.

static bool take_u32(const uint8_t *&cur, const uint8_t *end, uint32_t &v) {
    if (end - cur < 4) {
        return false;
    }
    v = get_u32_le(cur);
    cur += 4;
    return true;
}

static bool take_u64(const uint8_t *&cur, const uint8_t *end, uint64_t &v) {
    if (end - cur < 8) {
        return false;
    }
    v = (uint64_t)get_u32_le(cur) | ((uint64_t)get_u32_le(cur + 4) << 32);
    cur += 8;
    return true;
}

static bool take_str(const uint8_t *&cur, const uint8_t *end, std::string &s) {
    uint32_t len = 0;
    if (!take_u32(cur, end, len) || (size_t)(end - cur) < len) {
        return false;
    }
    s.assign((const char *)cur, len);
    cur += len;
    return true;
}

static bool take_value(const uint8_t *&cur, const uint8_t *end, Value &v, size_t depth) {
    if (cur == end || depth > kMaxDepth) {
        return false;
    }
    v = Value();
    v.tag = *cur++;
    uint64_t bits = 0;
    switch (v.tag) {
    case TAG_NIL:
        return true;
    case TAG_ERR:
        return take_u32(cur, end, v.code) && take_str(cur, end, v.str);
    case TAG_STR:
        return take_str(cur, end, v.str);
    case TAG_INT:
        if (!take_u64(cur, end, bits)) {
            return false;
        }
        v.num = (int64_t)bits;
        return true;
    case TAG_DBL:
        if (!take_u64(cur, end, bits)) {
            return false;
        }
        memcpy(&v.dbl, &bits, 8);
        return true;
    case TAG_ARR: {
        uint32_t n = 0;
        // Every element takes at least one byte, so a count larger than
        // what is left is a lie. Checked before allocating anything.
        if (!take_u32(cur, end, n) || n > (size_t)(end - cur)) {
            return false;
        }
        v.items.resize(n);
        for (Value &item : v.items) {
            if (!take_value(cur, end, item, depth + 1)) {
                return false;
            }
        }
        return true;
    }
    default:
        return false;  // unknown tag
    }
}

int32_t parse_value(const uint8_t *data, size_t size, Value &out) {
    const uint8_t *end = data + size;
    if (!take_value(data, end, out, 0) || data != end) {
        return -1;
    }
    return 0;
}
