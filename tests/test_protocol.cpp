#include <errno.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>
#include <thread>

#include "check.h"
#include "net.h"
#include "protocol.h"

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
    return check_summary();
}
