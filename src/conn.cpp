#include "conn.h"

#include <errno.h>
#include <limits.h>
#include <netinet/in.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net.h"
#include "protocol.h"

Conn *handle_accept(int listen_fd, Database *db) {
    struct sockaddr_in peer = {};
    socklen_t peer_len = sizeof(peer);
    int fd = accept(listen_fd, (struct sockaddr *)&peer, &peer_len);
    if (fd < 0) {
        return nullptr;
    }
    fd_set_nonblocking(fd);

    Conn *conn = new Conn();
    conn->fd = fd;
    conn->db = db;
    conn->want_read = true;
    return conn;
}

// Parse one request from the front of incoming, if a whole one is there,
// run it and queue the reply. Returns false when more data is needed or
// the connection should close.
static bool try_one_request(Conn *conn) {
    if (conn->incoming.size() < kHeaderSize) {
        return false;
    }
    uint32_t len = get_u32_le(conn->incoming.data());
    if (len > kMaxMsg) {
        conn->want_close = true;
        return false;
    }
    if (kHeaderSize + len > conn->incoming.size()) {
        return false;
    }
    const uint8_t *body = conn->incoming.data() + kHeaderSize;

    std::vector<std::string> cmd;
    if (parse_request(body, len, cmd) < 0) {
        conn->want_close = true;  // the framing is fine but the body is junk
        return false;
    }
    run_command(*conn->db, cmd, conn->outgoing);

    conn->incoming.consume(kHeaderSize + len);
    return true;
}

void handle_read(Conn *conn) {
    uint8_t rbuf[64 * 1024];
    ssize_t n = read(conn->fd, rbuf, sizeof(rbuf));
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
        return;  // spurious wakeup, poll again
    }
    if (n <= 0) {
        conn->want_close = true;  // error or EOF
        return;
    }
    conn->incoming.append(rbuf, (size_t)n);

    // A single read can hold several pipelined requests. Answer all of
    // them before switching to writing.
    while (try_one_request(conn)) {
    }

    if (!conn->outgoing.empty()) {
        conn->want_read = false;
        conn->want_write = true;
        // The client is most likely waiting for this reply, so the socket
        // is almost always writable. Try now and save a trip through poll().
        // If it is not, handle_write sees EAGAIN and we wait for POLLOUT.
        handle_write(conn);
    }
}

void handle_write(Conn *conn) {
    ssize_t n = write(conn->fd, conn->outgoing.data(), conn->outgoing.size());
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
        return;
    }
    if (n < 0) {
        conn->want_close = true;
        return;
    }
    conn->outgoing.consume((size_t)n);

    if (conn->outgoing.empty()) {
        conn->want_read = true;
        conn->want_write = false;
    }
}

void idle_touch(DList *idle_list, Conn *conn, uint64_t now_ms) {
    conn->last_active_ms = now_ms;
    dlist_detach(&conn->idle_node);
    dlist_insert_before(idle_list, &conn->idle_node);
}

static Conn *oldest(const DList *idle_list) {
    return container_of(idle_list->next, Conn, idle_node);
}

int idle_wait_ms(const DList *idle_list, uint64_t now_ms, uint64_t timeout_ms) {
    if (dlist_empty(idle_list)) {
        return -1;
    }
    uint64_t due = oldest(idle_list)->last_active_ms + timeout_ms;
    if (due <= now_ms) {
        return 0;
    }
    uint64_t wait = due - now_ms;
    return wait > INT_MAX ? INT_MAX : (int)wait;
}

Conn *idle_expired(const DList *idle_list, uint64_t now_ms, uint64_t timeout_ms) {
    if (dlist_empty(idle_list)) {
        return nullptr;
    }
    Conn *conn = oldest(idle_list);
    return conn->last_active_ms + timeout_ms <= now_ms ? conn : nullptr;
}
