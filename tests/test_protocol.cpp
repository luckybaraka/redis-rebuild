#include <errno.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "net.h"
#include "protocol.h"
#include "serialize.h"

struct Pair {
    int a;
    int b;
    Pair() {
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) < 0) {
            die("socketpair");
        }
        a = fds[0];
        b = fds[1];
    }
    ~Pair() {
        close(a);
        close(b);
    }
};

static void test_round_trip() {
    Pair p;
    std::string got;
    CHECK_EQ(send_frame(p.a, "hello", 5), 0);
    CHECK_EQ(recv_frame(p.b, got), 0);
    CHECK(got == "hello");
}

static void test_empty_message() {
    Pair p;
    std::string got = "leftover";
    CHECK_EQ(send_frame(p.a, "", 0), 0);
    CHECK_EQ(recv_frame(p.b, got), 0);
    CHECK(got.empty());
}

static void test_header_is_little_endian() {
    Pair p;
    std::string body(258, 'x');  // 258 = 0x0102
    CHECK_EQ(send_frame(p.a, body.data(), body.size()), 0);

    unsigned char header[4];
    CHECK_EQ(read_full(p.b, (char *)header, 4), 0);
    CHECK_EQ(header[0], 0x02);
    CHECK_EQ(header[1], 0x01);
    CHECK_EQ(header[2], 0x00);
    CHECK_EQ(header[3], 0x00);
}

static void test_max_size_accepted() {
    Pair p;
    std::string body(kMaxMsg, 'z');
    std::string got;
    // Far bigger than the socket buffer, so the reader has to run alongside.
    std::thread reader([&] { CHECK_EQ(recv_frame(p.b, got), 0); });
    CHECK_EQ(send_frame(p.a, body.data(), body.size()), 0);
    reader.join();
    CHECK(got == body);
}

static void test_send_rejects_oversized() {
    Pair p;
    std::string body(kMaxMsg + 1, 'z');
    CHECK_EQ(send_frame(p.a, body.data(), body.size()), -1);
}

static void test_recv_rejects_oversized_header() {
    Pair p;
    uint8_t header[4];
    put_u32_le(header, kMaxMsg + 1);
    write_all(p.a, (const char *)header, 4);
    std::string got;
    CHECK_EQ(recv_frame(p.b, got), -1);
}

// Several frames written back to back must come out one at a time, in
// order. The length prefix is what keeps them apart.
static void test_pipelined_frames() {
    Pair p;
    const char *msgs[] = {"one", "", "three", "four"};
    for (const char *m : msgs) {
        CHECK_EQ(send_frame(p.a, m, strlen(m)), 0);
    }
    for (const char *m : msgs) {
        std::string got;
        CHECK_EQ(recv_frame(p.b, got), 0);
        CHECK(got == m);
    }
}

static void test_clean_eof() {
    Pair p;
    shutdown(p.a, SHUT_WR);
    std::string got;
    CHECK_EQ(recv_frame(p.b, got), -1);
    CHECK_EQ(errno, 0);
}

static void test_eof_inside_body() {
    Pair p;
    const char partial[] = {0x0a, 0x00, 0x00, 0x00, 'a', 'b', 'c'};  // says 10, sends 3
    write_all(p.a, partial, sizeof(partial));
    shutdown(p.a, SHUT_WR);
    std::string got;
    CHECK_EQ(recv_frame(p.b, got), -1);
}

static std::vector<std::string> round_trip(const std::vector<std::string> &cmd) {
    std::string body;
    encode_request(cmd, body);
    std::vector<std::string> parsed = {"stale"};
    CHECK_EQ(parse_request((const uint8_t *)body.data(), body.size(), parsed), 0);
    return parsed;
}

static void test_request_round_trip() {
    std::vector<std::string> cmd = {"set", "name", "lucky"};
    CHECK(round_trip(cmd) == cmd);
}

static void test_request_with_binary_and_empty_strings() {
    std::vector<std::string> cmd = {"set", std::string("a\0b", 3), ""};
    CHECK(round_trip(cmd) == cmd);
    CHECK(round_trip({}).empty());
}

static void test_request_layout() {
    std::string body;
    encode_request({"get", "k"}, body);
    const char want[] = "\x02\0\0\0" "\x03\0\0\0get" "\x01\0\0\0k";
    CHECK(body == std::string(want, sizeof(want) - 1));
}

static void test_request_rejects_truncation() {
    std::string body;
    encode_request({"set", "key", "value"}, body);
    std::vector<std::string> cmd;
    // Every proper prefix is malformed.
    for (size_t n = 0; n < body.size(); n++) {
        CHECK_EQ(parse_request((const uint8_t *)body.data(), n, cmd), -1);
    }
}

static void test_request_rejects_trailing_bytes() {
    std::string body;
    encode_request({"get", "k"}, body);
    body += "x";
    std::vector<std::string> cmd;
    CHECK_EQ(parse_request((const uint8_t *)body.data(), body.size(), cmd), -1);
}

static void test_request_rejects_too_many_args() {
    uint8_t body[4];
    put_u32_le(body, kMaxArgs + 1);
    std::vector<std::string> cmd;
    CHECK_EQ(parse_request(body, 4, cmd), -1);
}

// A string length far past the end of the body must not be trusted.
static void test_request_rejects_huge_string_length() {
    uint8_t body[8];
    put_u32_le(body, 1);
    put_u32_le(body + 4, 0xffffffff);
    std::vector<std::string> cmd;
    CHECK_EQ(parse_request(body, 8, cmd), -1);
}

static void test_response_frame_layout() {
    Buffer out;
    size_t start = begin_response(out);
    out.append((const uint8_t *)"abc", 3);
    end_response(out, start);

    const char want[] = "\x03\0\0\0" "abc";
    CHECK(std::string((const char *)out.data(), out.size()) ==
          std::string(want, sizeof(want) - 1));
}

// Responses are appended after whatever is already queued, and each
// length covers only its own frame.
static void test_responses_back_to_back() {
    Buffer out;
    size_t a = begin_response(out);
    end_response(out, a);
    size_t b = begin_response(out);
    out.append((const uint8_t *)"oops", 4);
    end_response(out, b);

    Pair p;
    write_all(p.a, (const char *)out.data(), out.size());

    std::string body;
    CHECK_EQ(recv_frame(p.b, body), 0);
    CHECK(body.empty());
    CHECK_EQ(recv_frame(p.b, body), 0);
    CHECK(body == "oops");
}

// Random bodies, plus valid requests with random bytes flipped. The parser
// must never crash or read out of bounds (make asan checks the latter),
// and anything it accepts must encode back to the same bytes.
static void test_parse_request_random_input() {
    srand(2026);
    std::vector<std::string> cmd;
    for (int i = 0; i < 50000; i++) {
        std::string body;
        if (i % 2 == 0) {
            size_t n = (size_t)(rand() % 64);
            for (size_t j = 0; j < n; j++) {
                body += (char)(rand() % 8);  // small bytes make plausible lengths
            }
        } else {
            encode_request({"set", "key", std::string((size_t)(rand() % 20), 'v')}, body);
            body[(size_t)rand() % body.size()] = (char)rand();
        }
        if (parse_request((const uint8_t *)body.data(), body.size(), cmd) == 0) {
            std::string again;
            encode_request(cmd, again);
            if (again != body) {
                CHECK(again == body);
                return;
            }
        }
    }
}

// A reply bigger than the limit becomes an error frame, and whatever was
// queued before it is left alone.
static void test_oversized_response_becomes_error() {
    Buffer out;
    size_t first = begin_response(out);
    out_str(out, "earlier reply");
    end_response(out, first);
    size_t kept = out.size();

    size_t start = begin_response(out);
    std::string huge(kMaxMsg, 'x');
    out_str(out, huge);  // tag and length push it over the limit
    end_response(out, start);

    uint32_t len = get_u32_le(out.data() + start);
    CHECK_EQ(start + kHeaderSize + len, out.size());
    Value v;
    CHECK_EQ(parse_value(out.data() + start + kHeaderSize, len, v), 0);
    CHECK_EQ(v.tag, TAG_ERR);
    CHECK_EQ(v.code, (uint32_t)ERR_TOO_BIG);

    CHECK_EQ(parse_value(out.data() + kHeaderSize, kept - kHeaderSize, v), 0);
    CHECK(v.str == "earlier reply");
}

int main() {
    RUN(test_round_trip);
    RUN(test_empty_message);
    RUN(test_header_is_little_endian);
    RUN(test_max_size_accepted);
    RUN(test_send_rejects_oversized);
    RUN(test_recv_rejects_oversized_header);
    RUN(test_pipelined_frames);
    RUN(test_clean_eof);
    RUN(test_eof_inside_body);
    RUN(test_request_round_trip);
    RUN(test_request_with_binary_and_empty_strings);
    RUN(test_request_layout);
    RUN(test_request_rejects_truncation);
    RUN(test_request_rejects_trailing_bytes);
    RUN(test_request_rejects_too_many_args);
    RUN(test_request_rejects_huge_string_length);
    RUN(test_parse_request_random_input);
    RUN(test_response_frame_layout);
    RUN(test_responses_back_to_back);
    RUN(test_oversized_response_becomes_error);
    return check_summary();
}
