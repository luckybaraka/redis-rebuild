#include <stdlib.h>

#include <string>

#include "buffer.h"
#include "check.h"

static void append_str(Buffer &buf, const std::string &s) {
    buf.append((const uint8_t *)s.data(), s.size());
}

static std::string contents(const Buffer &buf) {
    return std::string((const char *)buf.data(), buf.size());
}

static void test_starts_empty() {
    Buffer buf;
    CHECK(buf.empty());
    CHECK_EQ(buf.size(), 0u);
}

static void test_append_then_consume() {
    Buffer buf;
    append_str(buf, "hello ");
    append_str(buf, "world");
    CHECK(contents(buf) == "hello world");

    buf.consume(6);
    CHECK(contents(buf) == "world");

    buf.consume(5);
    CHECK(buf.empty());
}

// Consuming should not copy anything: the remaining bytes stay where they
// were and the data pointer moves forward.
static void test_consume_does_not_move_data() {
    Buffer buf;
    append_str(buf, "abcdef");
    const uint8_t *before = buf.data();
    buf.consume(2);
    CHECK(buf.data() == before + 2);
}

static void test_reuses_space_after_consume() {
    Buffer buf;
    std::string block(1000, 'a');
    append_str(buf, block);
    buf.consume(900);  // 100 live bytes near the end
    const uint8_t *front = buf.data() - 900;

    append_str(buf, std::string(800, 'b'));  // fits once the data slides back
    CHECK(buf.data() == front);
    CHECK(contents(buf) == std::string(100, 'a') + std::string(800, 'b'));
}

static void test_grows_when_full() {
    Buffer buf;
    std::string expected;
    for (int i = 0; i < 1000; i++) {
        std::string piece = std::to_string(i) + ",";
        append_str(buf, piece);
        expected += piece;
    }
    CHECK(contents(buf) == expected);
}

static void test_truncate_drops_from_the_back() {
    Buffer buf;
    append_str(buf, "keep this, drop that");
    buf.consume(5);
    buf.truncate(4);
    CHECK(contents(buf) == "this");
    append_str(buf, "!");
    CHECK(contents(buf) == "this!");
    buf.truncate(0);
    CHECK(buf.empty());
}

static void test_append_nothing() {
    Buffer buf;
    buf.append(nullptr, 0);
    CHECK(buf.empty());
}

// Random appends and consumes, checked against std::string doing the same
// thing the slow way.
static void test_matches_reference_model() {
    Buffer buf;
    std::string model;
    srand(12345);
    for (int step = 0; step < 20000; step++) {
        if (rand() % 3 != 0) {
            std::string piece((size_t)(rand() % 300), (char)('a' + step % 26));
            append_str(buf, piece);
            model += piece;
        } else if (!model.empty()) {
            size_t n = (size_t)rand() % (model.size() + 1);
            buf.consume(n);
            model.erase(0, n);
        }
        if (buf.size() != model.size()) {
            CHECK_EQ(buf.size(), model.size());
            return;
        }
    }
    CHECK(contents(buf) == model);
}

int main() {
    RUN(test_starts_empty);
    RUN(test_append_then_consume);
    RUN(test_consume_does_not_move_data);
    RUN(test_reuses_space_after_consume);
    RUN(test_grows_when_full);
    RUN(test_truncate_drops_from_the_back);
    RUN(test_append_nothing);
    RUN(test_matches_reference_model);
    return check_summary();
}
