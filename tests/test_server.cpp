// End-to-end tests against the real server binary.
#include <errno.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "check.h"
#include "net.h"
#include "protocol.h"
#include "server_proc.h"
#include "wire.h"

static ServerProc g_srv;

static int connect_or_die() {
    return connect_or_die(g_srv);
}

static bool server_alive() {
    return server_alive(g_srv);
}

static void test_set_get_del() {
    int fd = connect_or_die();
    Value r;
    send_cmd(fd, {"get", "e2e"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.tag, TAG_NIL);

    send_cmd(fd, {"set", "e2e", "hello"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.tag, TAG_NIL);

    send_cmd(fd, {"get", "e2e"});
    CHECK(recv_reply(fd, r));
    CHECK(r.str == "hello");

    send_cmd(fd, {"del", "e2e"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.num, 1);
    send_cmd(fd, {"get", "e2e"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.tag, TAG_NIL);
    close(fd);
}

// Data written on one connection is visible on another: there is one
// keyspace for the whole server.
static void test_keyspace_is_shared() {
    int writer = connect_or_die();
    int reader = connect_or_die();
    Value r;
    send_cmd(writer, {"set", "shared", "yes"});
    CHECK(recv_reply(writer, r));
    send_cmd(reader, {"get", "shared"});
    CHECK(recv_reply(reader, r));
    CHECK(r.str == "yes");
    close(writer);
    close(reader);
}

// SET of a 16 MiB value between two small commands, all pipelined, then
// GET it back. The value is far bigger than any socket buffer, so the
// server needs many loop passes to read it and to write the GET reply.
static void test_large_value_in_pipeline() {
    int fd = connect_or_die();
    std::string big(16 << 20, '\0');
    for (size_t i = 0; i < big.size(); i++) {
        big[i] = (char)('a' + i % 26);
    }

    CHECK_EQ(send_cmd(fd, {"set", "small", "1"}), 0);
    CHECK_EQ(send_cmd(fd, {"set", "big", big}), 0);
    CHECK_EQ(send_cmd(fd, {"get", "small"}), 0);
    Value r;
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.tag, TAG_NIL);
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.tag, TAG_NIL);
    CHECK(recv_reply(fd, r));
    CHECK(r.str == "1");

    CHECK_EQ(send_cmd(fd, {"get", "big"}), 0);
    CHECK(recv_reply(fd, r));
    CHECK(r.str == big);
    close(fd);
}

// Open many connections, then talk to them in an interleaved order. A
// server that handled one client at a time would never get past the
// first.
static void test_many_clients_at_once() {
    const int n = 100;
    std::vector<int> fds;
    for (int i = 0; i < n; i++) {
        fds.push_back(connect_or_die());
    }
    for (int i = n - 1; i >= 0; i--) {
        std::string id = std::to_string(i);
        CHECK_EQ(send_cmd(fds[i], {"set", "client:" + id, id}), 0);
        CHECK_EQ(send_cmd(fds[i], {"get", "client:" + id}), 0);
    }
    for (int i = 0; i < n; i++) {
        Value r;
        CHECK(recv_reply(fds[i], r));
        CHECK(recv_reply(fds[i], r));
        CHECK(r.str == std::to_string(i));
        close(fds[i]);
    }
}

// 20k SETs pipelined on one connection push the keyspace through
// several resizes while the server is busy. Every key must read back.
static void test_keyspace_grows_under_load() {
    int fd = connect_or_die();
    const int n = 20000;
    for (int i = 0; i < n; i++) {
        send_cmd(fd, {"set", "load:" + std::to_string(i), std::to_string(i)});
    }
    Value r;
    int ok = 0;
    for (int i = 0; i < n; i++) {
        ok += recv_reply(fd, r) && r.tag == TAG_NIL;
    }
    CHECK_EQ(ok, n);

    for (int i = 0; i < n; i++) {
        send_cmd(fd, {"get", "load:" + std::to_string(i)});
    }
    int matched = 0;
    for (int i = 0; i < n; i++) {
        matched += recv_reply(fd, r) && r.str == std::to_string(i);
    }
    CHECK_EQ(matched, n);
    close(fd);
}

// A 10k-player leaderboard: pipeline the ZADDs, page through it with
// ZQUERY 100 at a time, and check order, completeness and ZRANK.
static void test_leaderboard() {
    int fd = connect_or_die();
    const int n = 10000;
    for (int i = 0; i < n; i++) {
        int score = (i * 7919) % n;  // a permutation of 0..n-1
        send_cmd(fd, {"zadd", "board", std::to_string(score), "p" + std::to_string(i)});
    }
    Value r;
    int added = 0;
    for (int i = 0; i < n; i++) {
        added += recv_reply(fd, r) && r.num == 1;
    }
    CHECK_EQ(added, n);

    // Page by seeking past the last (score, name) seen, with offset 1.
    std::string last_score = "-inf", last_name;
    int64_t offset = 0;
    int seen = 0;
    bool ordered = true;
    double prev = -1;
    while (true) {
        send_cmd(fd, {"zquery", "board", last_score, last_name, std::to_string(offset), "100"});
        if (!recv_reply(fd, r) || r.items.empty()) {
            break;
        }
        for (size_t i = 0; i + 1 < r.items.size(); i += 2) {
            ordered = ordered && r.items[i + 1].dbl > prev;
            prev = r.items[i + 1].dbl;
            seen++;
        }
        last_name = r.items[r.items.size() - 2].str;
        last_score = std::to_string((int64_t)prev);
        offset = 1;
    }
    CHECK_EQ(seen, n);
    CHECK(ordered);

    // Score s sits at rank s, since the scores are exactly 0..n-1.
    send_cmd(fd, {"zrank", "board", "p1"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.num, 7919 % n);
    close(fd);
}

// A sorted set big enough to be freed on the server's worker threads.
// DEL answers at once, the key is gone, and the server carries on while
// the members are freed in the background.
static void test_delete_large_sorted_set() {
    int fd = connect_or_die();
    const int n = 20000;
    for (int i = 0; i < n; i++) {
        send_cmd(fd, {"zadd", "huge", std::to_string(i), "m" + std::to_string(i)});
    }
    Value r;
    for (int i = 0; i < n; i++) {
        recv_reply(fd, r);
    }
    send_cmd(fd, {"del", "huge"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.num, 1);
    send_cmd(fd, {"zscore", "huge", "m1"});
    CHECK(recv_reply(fd, r));
    CHECK_EQ(r.tag, TAG_NIL);

    // Recreate and overwrite with SET, the other path that hands a set off.
    for (int i = 0; i < n; i++) {
        send_cmd(fd, {"zadd", "huge", std::to_string(i), "m" + std::to_string(i)});
    }
    send_cmd(fd, {"set", "huge", "small now"});
    for (int i = 0; i <= n; i++) {
        recv_reply(fd, r);
    }
    send_cmd(fd, {"get", "huge"});
    CHECK(recv_reply(fd, r));
    CHECK(r.str == "small now");
    CHECK(server_alive());
    close(fd);
}

static void test_oversized_request_closes_connection() {
    int fd = connect_or_die();
    uint8_t header[4];
    put_u32_le(header, kMaxMsg + 1);
    write_all(fd, (const char *)header, 4);

    std::string reply;
    CHECK_EQ(recv_frame(fd, reply), -1);
    CHECK_EQ(errno, 0);  // closed by the server, not a socket error
    close(fd);
    CHECK(server_alive());
}

// A client that leaves halfway through a big request must not disturb
// anyone else.
static void test_client_leaving_mid_request() {
    int fd = connect_or_die();
    uint8_t header[4];
    put_u32_le(header, 1 << 20);
    write_all(fd, (const char *)header, 4);
    std::string half(512 << 10, 'x');
    write_all(fd, half.data(), half.size());
    close(fd);

    int other = connect_or_die();
    Value r;
    CHECK_EQ(send_cmd(other, {"set", "after", "still here"}), 0);
    CHECK(recv_reply(other, r));
    CHECK_EQ(send_cmd(other, {"get", "after"}), 0);
    CHECK(recv_reply(other, r));
    CHECK(r.str == "still here");
    close(other);
    CHECK(server_alive());
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    alarm(60);  // fail loudly rather than hang if the server deadlocks

    g_srv = start_server();
    RUN(test_set_get_del);
    RUN(test_keyspace_is_shared);
    RUN(test_large_value_in_pipeline);
    RUN(test_many_clients_at_once);
    RUN(test_keyspace_grows_under_load);
    RUN(test_leaderboard);
    RUN(test_delete_large_sorted_set);
    RUN(test_oversized_request_closes_connection);
    RUN(test_client_leaving_mid_request);
    stop_server(g_srv);
    return check_summary();
}
