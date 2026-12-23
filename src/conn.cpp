#include "conn.h"

#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net.h"
#include "protocol.h"

static void buf_append(std::vector<uint8_t> &buf, const uint8_t *data, size_t len) {
    buf.insert(buf.end(), data, data + len);
}

static void buf_consume(std::vector<uint8_t> &buf, size_t n) {
    buf.erase(buf.begin(), buf.begin() + n);
}

Conn *handle_accept(int listen_fd) {
    struct sockaddr_in peer = {};
    socklen_t peer_len = sizeof(peer);
    int fd = accept(listen_fd, (struct sockaddr *)&peer, &peer_len);
    if (fd < 0) {
        return nullptr;
    }
    fd_set_nonblocking(fd);

    Conn *conn = new Conn();
    conn->fd = fd;
    conn->want_read = true;
    return conn;
}

// Parse one request from the front of incoming, if a whole one is there,
// and queue the reply. Returns false when more data is needed.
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

    // Echo the request back for now.
    uint8_t header[kHeaderSize];
    put_u32_le(header, len);
    buf_append(conn->outgoing, header, kHeaderSize);
    buf_append(conn->outgoing, body, len);

    buf_consume(conn->incoming, kHeaderSize + len);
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
    buf_append(conn->incoming, rbuf, (size_t)n);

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
    buf_consume(conn->outgoing, (size_t)n);

    if (conn->outgoing.empty()) {
        conn->want_read = true;
        conn->want_write = false;
    }
}
