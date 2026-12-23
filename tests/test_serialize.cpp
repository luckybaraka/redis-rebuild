#include <math.h>
#include <stdlib.h>

#include <string>

#include "check.h"
#include "serialize.h"

static std::string bytes(const Buffer &b) {
    return std::string((const char *)b.data(), b.size());
}

static bool decode(const Buffer &b, Value &v) {
    return parse_value(b.data(), b.size(), v) == 0;
}

static void test_nil_layout() {
    Buffer b;
    out_nil(b);
    CHECK(bytes(b) == std::string("\0", 1));
    Value v;
    CHECK(decode(b, v));
    CHECK_EQ(v.tag, TAG_NIL);
}

static void test_string_layout() {
    Buffer b;
    out_str(b, "hi");
    CHECK(bytes(b) == std::string("\x02\x02\0\0\0hi", 7));
    Value v;
    CHECK(decode(b, v));
    CHECK_EQ(v.tag, TAG_STR);
    CHECK(v.str == "hi");
}

static void test_binary_and_empty_strings() {
    Buffer b;
    out_arr(b, 2);
    out_str(b, std::string("a\0b", 3));
    out_str(b, "");
    Value v;
    CHECK(decode(b, v));
    CHECK(v.items[0].str == std::string("a\0b", 3));
    CHECK(v.items[1].str.empty());
}

static void test_integer_layout_and_range() {
    Buffer b;
    out_int(b, 1);
    CHECK(bytes(b) == std::string("\x03\x01\0\0\0\0\0\0\0", 9));

    for (int64_t n : {(int64_t)0, (int64_t)-1, INT64_MIN, INT64_MAX}) {
        Buffer one;
        out_int(one, n);
        Value v;
        CHECK(decode(one, v));
        CHECK_EQ(v.tag, TAG_INT);
        CHECK_EQ(v.num, n);
    }
}

static void test_doubles() {
    for (double d : {0.0, -0.0, 1.5, -1e300, (double)INFINITY}) {
        Buffer b;
        out_dbl(b, d);
        Value v;
        CHECK(decode(b, v));
        CHECK_EQ(v.tag, TAG_DBL);
        CHECK(v.dbl == d && signbit(v.dbl) == signbit(d));
    }
    Buffer b;
    out_dbl(b, NAN);
    Value v;
    CHECK(decode(b, v));
    CHECK(isnan(v.dbl));
}

static void test_error() {
    Buffer b;
    out_err(b, ERR_UNKNOWN, "unknown command");
    Value v;
    CHECK(decode(b, v));
    CHECK_EQ(v.tag, TAG_ERR);
    CHECK_EQ(v.code, (uint32_t)ERR_UNKNOWN);
    CHECK(v.str == "unknown command");
}

static void test_nested_arrays() {
    Buffer b;
    out_arr(b, 3);
    out_int(b, 7);
    out_arr(b, 2);
    out_str(b, "x");
    out_nil(b);
    out_arr(b, 0);

    Value v;
    CHECK(decode(b, v));
    CHECK_EQ(v.tag, TAG_ARR);
    CHECK_EQ(v.items.size(), 3u);
    CHECK_EQ(v.items[0].num, 7);
    CHECK_EQ(v.items[1].items.size(), 2u);
    CHECK(v.items[1].items[0].str == "x");
    CHECK_EQ(v.items[1].items[1].tag, TAG_NIL);
    CHECK(v.items[2].items.empty());
}

// Count filled in after the items, with something already in the buffer
// ahead of the array.
static void test_array_with_late_count() {
    Buffer b;
    out_str(b, "before");
    size_t start = b.size();
    size_t pos = out_begin_arr(b);
    out_int(b, 1);
    out_int(b, 2);
    out_end_arr(b, pos, 2);

    Value v;
    CHECK_EQ(parse_value(b.data() + start, b.size() - start, v), 0);
    CHECK_EQ(v.items.size(), 2u);
    CHECK_EQ(v.items[1].num, 2);

    Buffer same;
    out_arr(same, 2);
    out_int(same, 1);
    out_int(same, 2);
    CHECK(bytes(same) == bytes(b).substr(start));
}

static void test_rejects_every_truncation() {
    Buffer b;
    out_arr(b, 4);
    out_str(b, "abc");
    out_int(b, 5);
    out_dbl(b, 2.5);
    out_err(b, ERR_BAD_ARG, "bad");
    Value v;
    for (size_t n = 0; n < b.size(); n++) {
        CHECK_EQ(parse_value(b.data(), n, v), -1);
    }
    CHECK_EQ(parse_value(b.data(), b.size(), v), 0);
}

static void test_rejects_trailing_bytes() {
    Buffer b;
    out_nil(b);
    out_nil(b);
    Value v;
    CHECK_EQ(parse_value(b.data(), b.size(), v), -1);
}

static void test_rejects_unknown_tag() {
    const uint8_t data[] = {9};
    Value v;
    CHECK_EQ(parse_value(data, 1, v), -1);
}

// An array header claiming 4 billion items, followed by nothing. Must
// fail without trying to allocate them.
static void test_rejects_huge_array_count() {
    const uint8_t data[] = {TAG_ARR, 0xff, 0xff, 0xff, 0xff};
    Value v;
    CHECK_EQ(parse_value(data, sizeof(data), v), -1);
}

static void test_rejects_deep_nesting() {
    Buffer ok, too_deep;
    for (size_t i = 0; i < kMaxDepth; i++) {
        out_arr(ok, 1);
    }
    out_nil(ok);
    for (size_t i = 0; i <= kMaxDepth; i++) {
        out_arr(too_deep, 1);
    }
    out_nil(too_deep);
    Value v;
    CHECK(decode(ok, v));
    CHECK(!decode(too_deep, v));
}

// Random bytes must never crash the decoder (make asan also checks for
// out-of-bounds reads).
static void test_random_input() {
    srand(99);
    Value v;
    for (int i = 0; i < 50000; i++) {
        uint8_t data[48];
        size_t n = (size_t)(rand() % (int)sizeof(data));
        for (size_t j = 0; j < n; j++) {
            data[j] = (uint8_t)(rand() % 7);  // mostly valid tags and small lengths
        }
        parse_value(data, n, v);
    }
    CHECK(true);
}

int main() {
    RUN(test_nil_layout);
    RUN(test_string_layout);
    RUN(test_binary_and_empty_strings);
    RUN(test_integer_layout_and_range);
    RUN(test_doubles);
    RUN(test_error);
    RUN(test_nested_arrays);
    RUN(test_array_with_late_count);
    RUN(test_rejects_every_truncation);
    RUN(test_rejects_trailing_bytes);
    RUN(test_rejects_unknown_tag);
    RUN(test_rejects_huge_array_count);
    RUN(test_rejects_deep_nesting);
    RUN(test_random_input);
    return check_summary();
}
