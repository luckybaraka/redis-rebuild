#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>

#include "check.h"
#include "conn.h"
#include "net.h"
#include "protocol.h"
#include "wire.h"

// A Conn on one end of a socketpair, with the other end playing client.
struct Fixture {
    Database db;
    Conn conn;
    int client = -1;
    Fixture() {
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) < 0) {
            die("socketpair");
        }
        fd_set_nonblocking(fds[0]);
        conn.fd = fds[0];
        conn.db = &db;
        conn.want_read = true;
        client = fds[1];
    }
    ~Fixture() {
        close(conn.fd);
        if (client >= 0) {
            close(client);
        }
    }
};

static void test_answers_one_request() {
    Fixture f;
    send_cmd(f.client, {"set", "k", "v"});

    // The reply goes out straight from handle_read, no handle_write needed.
    handle_read(&f.conn);
    CHECK(f.conn.want_read);
    CHECK(!f.conn.want_write);
    CHECK(!f.conn.want_close);
    CHECK(f.conn.outgoing.empty());

    Value v;
    CHECK(recv_reply(f.client, v));
    CHECK_EQ(v.tag, TAG_NIL);
}

// The request arrives in two pieces. Nothing should be answered until the
// whole frame is in.
static void test_waits_for_whole_request() {
    Fixture f;
    std::vector<std::string> set = {"set", "key", "value"};
    Buffer ignored;
    run_command(f.db, set, ignored);
    std::string body;
    encode_request({"get", "key"}, body);
    uint8_t header[4];
    put_u32_le(header, (uint32_t)body.size());

    write_all(f.client, (const char *)header, 4);
    handle_read(&f.conn);
    CHECK(f.conn.outgoing.empty());
    CHECK(f.conn.want_read);

    write_all(f.client, body.data(), 5);
    handle_read(&f.conn);
    CHECK(f.conn.outgoing.empty());

    write_all(f.client, body.data() + 5, body.size() - 5);
    handle_read(&f.conn);
    CHECK(f.conn.incoming.empty());

    Value v;
    CHECK(recv_reply(f.client, v));
    CHECK(v.str == "value");
}

// Three requests sent back to back usually land in one read(). All three
// must be answered, in order, without waiting for more input.
static void test_answers_pipelined_requests() {
    Fixture f;
    send_cmd(f.client, {"set", "k", "one"});
    send_cmd(f.client, {"get", "k"});
    send_cmd(f.client, {"get", "missing"});

    handle_read(&f.conn);
    CHECK(f.conn.incoming.empty());

    Value v;
    CHECK(recv_reply(f.client, v));
    CHECK_EQ(v.tag, TAG_NIL);
    CHECK(recv_reply(f.client, v));
    CHECK(v.str == "one");
    CHECK(recv_reply(f.client, v));
    CHECK_EQ(v.tag, TAG_NIL);
}

static void test_closes_on_oversized_length() {
    Fixture f;
    uint8_t header[4];
    put_u32_le(header, kMaxMsg + 1);
    write_all(f.client, (const char *)header, 4);

    handle_read(&f.conn);
    CHECK(f.conn.want_close);
}

// A well-framed message whose body is not a valid command list.
static void test_closes_on_malformed_body() {
    Fixture f;
    send_frame(f.client, "junk", 4);
    handle_read(&f.conn);
    CHECK(f.conn.want_close);
    CHECK(f.conn.outgoing.empty());
}

static void test_closes_on_eof() {
    Fixture f;
    shutdown(f.client, SHUT_WR);
    handle_read(&f.conn);
    CHECK(f.conn.want_close);
}

static void test_read_without_data_is_harmless() {
    Fixture f;
    handle_read(&f.conn);
    CHECK(!f.conn.want_close);
    CHECK(f.conn.want_read);
}

static void test_write_to_closed_peer_closes() {
    Fixture f;
    send_cmd(f.client, {"get", "k"});
    shutdown(f.client, SHUT_RD);  // client will not read the reply
    close(f.client);
    f.client = -1;

    handle_read(&f.conn);
    CHECK(f.conn.want_close);
}

// When the reply is bigger than the socket buffer, the write comes up
// short and then hits EAGAIN. The connection must keep the rest and wait
// for POLLOUT, not treat it as an error.
static void test_partial_write_waits_for_pollout() {
    Fixture f;
    std::string big(4 << 20, 'b');
    f.conn.outgoing.append((const uint8_t *)big.data(), big.size());
    f.conn.want_read = false;
    f.conn.want_write = true;

    handle_write(&f.conn);
    CHECK(!f.conn.want_close);
    CHECK(f.conn.want_write);
    CHECK(!f.conn.outgoing.empty());
    CHECK(f.conn.outgoing.size() < big.size());

    handle_write(&f.conn);  // socket still full: EAGAIN, nothing changes
    CHECK(!f.conn.want_close);
    CHECK(f.conn.want_write);

    // Drain the client side as poll() would allow, and finish the write.
    std::string got;
    char buf[64 * 1024];
    while (got.size() < big.size()) {
        ssize_t n = read(f.client, buf, sizeof(buf));
        if (n <= 0) {
            break;
        }
        got.append(buf, (size_t)n);
        if (!f.conn.outgoing.empty()) {
            handle_write(&f.conn);
        }
    }
    CHECK(got == big);
    CHECK(f.conn.want_read);
    CHECK(!f.conn.want_write);
}

static void test_accept_makes_nonblocking_conn() {
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;  // let the kernel pick a free port
    CHECK_EQ(bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)), 0);
    CHECK_EQ(listen(listen_fd, 1), 0);
    socklen_t len = sizeof(addr);
    getsockname(listen_fd, (struct sockaddr *)&addr, &len);

    int client = socket(AF_INET, SOCK_STREAM, 0);
    CHECK_EQ(connect(client, (struct sockaddr *)&addr, sizeof(addr)), 0);

    Database db;
    Conn *conn = handle_accept(listen_fd, &db);
    CHECK(conn != nullptr);
    if (conn) {
        CHECK(conn->want_read);
        CHECK(conn->db == &db);
        char c;
        CHECK_EQ(read(conn->fd, &c, 1), -1);
        CHECK(errno == EAGAIN || errno == EWOULDBLOCK);
        close(conn->fd);
        delete conn;
    }
    close(client);
    close(listen_fd);
}

// Idle list bookkeeping, with made-up timestamps instead of sleeping.

static void test_idle_wait_with_no_connections() {
    DList idle;
    CHECK_EQ(idle_wait_ms(&idle, 1000, 500), -1);
    CHECK(idle_expired(&idle, 1000, 500) == nullptr);
}

static void test_idle_wait_counts_down_to_oldest() {
    DList idle;
    Conn a, b;
    idle_touch(&idle, &a, 1000);
    idle_touch(&idle, &b, 1200);
    CHECK_EQ(idle_wait_ms(&idle, 1000, 500), 500);  // a is due at 1500
    CHECK_EQ(idle_wait_ms(&idle, 1400, 500), 100);
    CHECK_EQ(idle_wait_ms(&idle, 1500, 500), 0);    // due now
    CHECK_EQ(idle_wait_ms(&idle, 9999, 500), 0);    // overdue
    dlist_detach(&a.idle_node);
    dlist_detach(&b.idle_node);
}

static void test_idle_expired_in_order() {
    DList idle;
    Conn a, b, c;
    idle_touch(&idle, &a, 100);
    idle_touch(&idle, &b, 200);
    idle_touch(&idle, &c, 300);

    CHECK(idle_expired(&idle, 299, 100) == &a);       // due at 200
    dlist_detach(&a.idle_node);                         // the server closes it
    CHECK(idle_expired(&idle, 299, 100) == nullptr);  // b is due at 300
    CHECK(idle_expired(&idle, 300, 100) == &b);
    dlist_detach(&b.idle_node);
    CHECK(idle_expired(&idle, 399, 100) == nullptr);
    CHECK(idle_expired(&idle, 400, 100) == &c);
    dlist_detach(&c.idle_node);
}

// Activity moves a connection to the back, so the one that has been quiet
// longest is always first in line.
static void test_touch_moves_to_back() {
    DList idle;
    Conn a, b;
    idle_touch(&idle, &a, 100);
    idle_touch(&idle, &b, 200);
    idle_touch(&idle, &a, 300);  // a did some IO
    CHECK(idle_expired(&idle, 1000, 100) == &b);
    CHECK_EQ(idle_wait_ms(&idle, 250, 100), 50);  // b, not a, sets the wait
    dlist_detach(&a.idle_node);
    dlist_detach(&b.idle_node);
}

// A huge timeout must not overflow poll()'s int argument.
static void test_idle_wait_is_clamped() {
    DList idle;
    Conn a;
    idle_touch(&idle, &a, 0);
    CHECK_EQ(idle_wait_ms(&idle, 0, (uint64_t)1 << 40), INT_MAX);
    dlist_detach(&a.idle_node);
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    RUN(test_answers_one_request);
    RUN(test_waits_for_whole_request);
    RUN(test_answers_pipelined_requests);
    RUN(test_closes_on_oversized_length);
    RUN(test_closes_on_malformed_body);
    RUN(test_closes_on_eof);
    RUN(test_read_without_data_is_harmless);
    RUN(test_write_to_closed_peer_closes);
    RUN(test_partial_write_waits_for_pollout);
    RUN(test_accept_makes_nonblocking_conn);
    RUN(test_idle_wait_with_no_connections);
    RUN(test_idle_wait_counts_down_to_oldest);
    RUN(test_idle_expired_in_order);
    RUN(test_touch_moves_to_back);
    RUN(test_idle_wait_is_clamped);
    return check_summary();
}
