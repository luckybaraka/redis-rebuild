// Key expiry against the real server, in real time.
#include <unistd.h>

#include "check.h"
#include "server_proc.h"
#include "wire.h"

static ServerProc g_srv;

static int64_t dbsize(int fd) {
    Value v;
    send_cmd(fd, {"dbsize"});
    return recv_reply(fd, v) ? v.num : -1;
}

// Keys with a TTL disappear on their own: DBSIZE does not check TTLs, so
// it only drops if the event loop really deletes them. No command touches
// the keys while they expire, so this also needs poll() to wake up for the
// expiry by itself: if it slept on, the DBSIZE request would wake it and be
// answered before the cleanup ran.
static void test_keys_expire_without_being_read() {
    int fd = connect_or_die(g_srv);
    Value v;
    for (int i = 0; i < 100; i++) {
        std::string key = "temp:" + std::to_string(i);
        send_cmd(fd, {"set", key, "v"});
        send_cmd(fd, {"pexpire", key, "150"});
    }
    send_cmd(fd, {"set", "forever", "v"});
    for (int i = 0; i < 201; i++) {
        recv_reply(fd, v);
    }
    CHECK_EQ(dbsize(fd), 101);

    usleep(400 * 1000);
    CHECK_EQ(dbsize(fd), 1);
    close(fd);
}

// More keys expiring at once than one loop pass deletes. They must all go,
// and the server must keep answering while it works through them.
static void test_mass_expiry_in_batches() {
    int fd = connect_or_die(g_srv);
    Value v;
    const int n = 10000;
    for (int i = 0; i < n; i++) {
        std::string key = "bulk:" + std::to_string(i);
        send_cmd(fd, {"set", key, "v"});
        send_cmd(fd, {"pexpire", key, "100"});
    }
    for (int i = 0; i < 2 * n; i++) {
        recv_reply(fd, v);
    }
    usleep(300 * 1000);
    CHECK_EQ(dbsize(fd), 1);  // only "forever" is left
    send_cmd(fd, {"get", "forever"});
    CHECK(recv_reply(fd, v));
    CHECK(v.str == "v");
    close(fd);
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    alarm(60);
    g_srv = start_server();
    RUN(test_keys_expire_without_being_read);
    RUN(test_mass_expiry_in_batches);
    stop_server(g_srv);
    return check_summary();
}
