#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

#include <vector>

#include "conn.h"
#include "net.h"

static const uint16_t kDefaultPort = 1234;

static int open_listener(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        die("socket");
    }

    // Lets a restarted server bind to the same port right away instead of
    // waiting for the old socket to leave TIME_WAIT.
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    struct sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
        die("bind");
    }
    if (listen(fd, SOMAXCONN) < 0) {
        die("listen");
    }
    fd_set_nonblocking(fd);
    return fd;
}

// The port the socket actually got. Differs from the requested one when
// that was 0, which asks the kernel for any free port.
static uint16_t bound_port(int fd) {
    struct sockaddr_in addr = {};
    socklen_t len = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *)&addr, &len) < 0) {
        die("getsockname");
    }
    return ntohs(addr.sin_port);
}

// Usage: server [port]. Port 0 picks any free port; the one chosen is
// printed on stderr, which is how the tests find it.
int main(int argc, char **argv) {
    uint16_t port = argc > 1 ? (uint16_t)atoi(argv[1]) : kDefaultPort;

    // A client that disconnects mid-reply should end its connection, not
    // the whole process.
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = open_listener(port);
    fprintf(stderr, "listening on port %u\n", bound_port(listen_fd));

    // Indexed by fd. The kernel hands out the lowest free fd, so this stays
    // compact.
    std::vector<Conn *> fd2conn;
    Database db;
    std::vector<struct pollfd> poll_args;

    while (true) {
        // Rebuild the poll list from each connection's intent. The listener
        // always goes first.
        poll_args.clear();
        poll_args.push_back({listen_fd, POLLIN, 0});
        for (Conn *conn : fd2conn) {
            if (!conn) {
                continue;
            }
            struct pollfd pfd = {conn->fd, POLLERR, 0};
            if (conn->want_read) {
                pfd.events |= POLLIN;
            }
            if (conn->want_write) {
                pfd.events |= POLLOUT;
            }
            poll_args.push_back(pfd);
        }

        int rv = poll(poll_args.data(), (nfds_t)poll_args.size(), -1);
        if (rv < 0 && errno == EINTR) {
            continue;
        }
        if (rv < 0) {
            die("poll");
        }

        if (poll_args[0].revents) {
            if (Conn *conn = handle_accept(listen_fd, &db)) {
                if (fd2conn.size() <= (size_t)conn->fd) {
                    fd2conn.resize(conn->fd + 1);
                }
                fd2conn[conn->fd] = conn;
            }
        }

        for (size_t i = 1; i < poll_args.size(); i++) {
            short ready = poll_args[i].revents;
            if (ready == 0) {
                continue;
            }
            Conn *conn = fd2conn[poll_args[i].fd];
            if (ready & POLLIN) {
                handle_read(conn);
            }
            if (ready & POLLOUT) {
                handle_write(conn);
            }
            if ((ready & POLLERR) || conn->want_close) {
                close(conn->fd);
                fd2conn[conn->fd] = nullptr;
                delete conn;
            }
        }
    }
}
