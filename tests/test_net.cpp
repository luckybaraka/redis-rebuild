#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>
#include <thread>

#include "check.h"
#include "clock.h"
#include "net.h"

static void make_pair(int fds[2]) {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) < 0) {
        die("socketpair");
    }
}

static void test_round_trip() {
    int fds[2];
    make_pair(fds);

    CHECK_EQ(write_all(fds[0], "hello", 5), 0);
    char buf[5] = {};
    CHECK_EQ(read_full(fds[1], buf, 5), 0);
    CHECK(memcmp(buf, "hello", 5) == 0);

    close(fds[0]);
    close(fds[1]);
}

// One read() may return only part of what was written. read_full has to
// keep going until it has everything.
static void test_read_full_joins_split_writes() {
    int fds[2];
    make_pair(fds);

    std::thread writer([&] {
        for (const char *piece : {"ab", "cd", "ef"}) {
            write_all(fds[0], piece, 2);
            usleep(10 * 1000);
        }
    });
    char buf[6] = {};
    CHECK_EQ(read_full(fds[1], buf, 6), 0);
    CHECK(memcmp(buf, "abcdef", 6) == 0);
    writer.join();

    close(fds[0]);
    close(fds[1]);
}

// A payload bigger than the socket buffer forces write() to return short
// counts, so write_all must loop.
static void test_large_payload() {
    int fds[2];
    make_pair(fds);

    std::string out(4 * 1024 * 1024, '\0');
    for (size_t i = 0; i < out.size(); i++) {
        out[i] = (char)(i % 251);
    }
    std::string in(out.size(), '\0');

    std::thread reader([&] { CHECK_EQ(read_full(fds[1], &in[0], in.size()), 0); });
    CHECK_EQ(write_all(fds[0], out.data(), out.size()), 0);
    reader.join();
    CHECK(in == out);

    close(fds[0]);
    close(fds[1]);
}

static void test_eof_before_full_read() {
    int fds[2];
    make_pair(fds);

    write_all(fds[0], "abc", 3);
    close(fds[0]);

    char buf[8];
    CHECK_EQ(read_full(fds[1], buf, 8), -1);
    CHECK_EQ(errno, 0);  // EOF, not an error

    close(fds[1]);
}

static void test_write_to_closed_peer() {
    int fds[2];
    make_pair(fds);
    close(fds[1]);

    signal(SIGPIPE, SIG_IGN);
    CHECK_EQ(write_all(fds[0], "x", 1), -1);
    CHECK_EQ(errno, EPIPE);

    close(fds[0]);
}

static void on_signal(int) {}

// A signal arriving while read() is blocked makes it fail with EINTR.
// That is not a real error, so read_full should retry and still succeed.
static void test_read_full_retries_after_eintr() {
    int fds[2];
    make_pair(fds);

    // No SA_RESTART, so the kernel does not retry read() for us.
    struct sigaction sa = {};
    sa.sa_handler = on_signal;
    sigaction(SIGUSR1, &sa, nullptr);

    pthread_t reader = pthread_self();
    std::thread helper([&] {
        usleep(50 * 1000);
        pthread_kill(reader, SIGUSR1);
        usleep(50 * 1000);
        write_all(fds[0], "ok", 2);
    });
    char buf[2] = {};
    CHECK_EQ(read_full(fds[1], buf, 2), 0);
    CHECK(memcmp(buf, "ok", 2) == 0);
    helper.join();

    signal(SIGUSR1, SIG_DFL);
    close(fds[0]);
    close(fds[1]);
}

static void test_nonblocking_read_returns_eagain() {
    int fds[2];
    make_pair(fds);
    fd_set_nonblocking(fds[1]);

    char c;
    CHECK_EQ(read(fds[1], &c, 1), -1);
    CHECK(errno == EAGAIN || errno == EWOULDBLOCK);

    write_all(fds[0], "x", 1);
    CHECK_EQ(read(fds[1], &c, 1), 1);

    close(fds[0]);
    close(fds[1]);
}

static void test_monotonic_clock_advances() {
    uint64_t start = monotonic_ms();
    usleep(50 * 1000);
    uint64_t elapsed = monotonic_ms() - start;
    CHECK(elapsed >= 50);
    CHECK(elapsed < 1000);  // generous, CI machines can be slow
}

int main() {
    RUN(test_round_trip);
    RUN(test_read_full_joins_split_writes);
    RUN(test_large_payload);
    RUN(test_eof_before_full_read);
    RUN(test_write_to_closed_peer);
    RUN(test_read_full_retries_after_eintr);
    RUN(test_nonblocking_read_returns_eagain);
    RUN(test_monotonic_clock_advances);
    return check_summary();
}
