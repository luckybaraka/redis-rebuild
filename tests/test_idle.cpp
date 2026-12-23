// Idle timeouts against the real server, started with a short timeout.
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "check.h"
#include "clock.h"
#include "server_proc.h"
#include "wire.h"

static const int kTimeoutMs = 300;
static ServerProc g_srv;  // started with -i kTimeoutMs

// Block on the socket until the server closes it. Gives up after 3s so a
// broken timeout fails the test instead of hanging it. Returns how long
// it took, or -1 if the connection was still open.
static int64_t ms_until_closed(int fd, uint64_t since) {
    struct timeval tv = {3, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    char c;
    ssize_t n = read(fd, &c, 1);
    if (n != 0) {
        return -1;  // data or a receive timeout, not EOF
    }
    return (int64_t)(monotonic_ms() - since);
}

static void test_idle_connection_is_closed() {
    uint64_t start = monotonic_ms();
    int fd = connect_or_die(g_srv);
    int64_t took = ms_until_closed(fd, start);
    CHECK(took >= kTimeoutMs - 50);  // not early (allow clock granularity)
    CHECK(took < kTimeoutMs + 1000); // and not much later
    close(fd);
}

// A client that sends half a request and stalls is idle too.
static void test_stalled_request_is_closed() {
    int fd = connect_or_die(g_srv);
    write_all(fd, "\x10\x00", 2);
    uint64_t start = monotonic_ms();
    int64_t took = ms_until_closed(fd, start);
    CHECK(took >= 0);
    CHECK(took < kTimeoutMs + 1000);
    close(fd);
}

// Activity resets the clock: a client sending a command every 100 ms for
// three timeout periods stays connected the whole time.
static void test_active_connection_stays_open() {
    int fd = connect_or_die(g_srv);
    Value v;
    bool ok = true;
    for (int i = 0; i < 9 && ok; i++) {
        usleep(100 * 1000);
        ok = send_cmd(fd, {"get", "k"}) == 0 && recv_reply(fd, v) && v.tag == TAG_NIL;
    }
    CHECK(ok);
    close(fd);
}

// Closing idle clients must not disturb the server or other clients.
static void test_server_keeps_serving() {
    int idle = connect_or_die(g_srv);
    usleep((kTimeoutMs + 200) * 1000);
    int fresh = connect_or_die(g_srv);
    Value v;
    CHECK_EQ(send_cmd(fresh, {"set", "after", "yes"}), 0);
    CHECK(recv_reply(fresh, v));
    CHECK(server_alive(g_srv));
    close(fresh);
    close(idle);
}

// -i 0 turns the timeout off.
static void test_timeout_can_be_disabled() {
    ServerProc srv = start_server({"-i", "0"});
    int fd = connect_or_die(srv);
    usleep(500 * 1000);
    Value v;
    CHECK_EQ(send_cmd(fd, {"get", "k"}), 0);
    CHECK(recv_reply(fd, v));
    close(fd);
    stop_server(srv);
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    alarm(60);

    g_srv = start_server({"-i", std::to_string(kTimeoutMs)});
    RUN(test_idle_connection_is_closed);
    RUN(test_stalled_request_is_closed);
    RUN(test_active_connection_stays_open);
    RUN(test_server_keeps_serving);
    stop_server(g_srv);
    RUN(test_timeout_can_be_disabled);
    return check_summary();
}
