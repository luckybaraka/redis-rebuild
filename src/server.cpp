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

#include "clock.h"
#include "conn.h"
#include "net.h"
#include "thread_pool.h"

static const uint16_t kDefaultPort = 1234;
// Close connections that have done no IO for this long. Redis leaves this
// off by default; a finite default here keeps abandoned and half-open
// connections from piling up.
static const uint64_t kDefaultIdleTimeoutMs = 5 * 60 * 1000;
// Most expired keys deleted per loop pass. If more are due, the next poll()
// returns at once, so clients still get served between batches.
static const size_t kMaxExpiresPerPass = 2000;
// Workers that free large values off the event loop.
static const size_t kWorkerThreads = 4;

// The sooner of two poll() timeouts, where -1 means no timeout.
static int sooner(int a, int b) {
    if (a < 0) {
        return b;
    }
    if (b < 0) {
        return a;
    }
    return a < b ? a : b;
}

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

static void usage() {
    fprintf(stderr, "usage: server [-i idle_timeout_ms] [port]\n"
                    "  port 0 picks any free port (printed on stderr)\n"
                    "  -i 0 disables the idle timeout\n");
    exit(2);
}

// Close a connection and forget it: socket, fd table slot, idle list.
static void conn_destroy(std::vector<Conn *> &fd2conn, Conn *conn) {
    close(conn->fd);
    fd2conn[conn->fd] = nullptr;
    dlist_detach(&conn->idle_node);
    delete conn;
}

int main(int argc, char **argv) {
    uint64_t idle_timeout_ms = kDefaultIdleTimeoutMs;
    int opt;
    while ((opt = getopt(argc, argv, "i:")) != -1) {
        if (opt == 'i') {
            idle_timeout_ms = strtoull(optarg, nullptr, 10);
        } else {
            usage();
        }
    }
    uint16_t port = optind < argc ? (uint16_t)atoi(argv[optind]) : kDefaultPort;

    // A client that disconnects mid-reply should end its connection, not
    // the whole process.
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = open_listener(port);
    fprintf(stderr, "listening on port %u\n", bound_port(listen_fd));

    // Indexed by fd. The kernel hands out the lowest free fd, so this stays
    // compact.
    std::vector<Conn *> fd2conn;
    ThreadPool pool;
    thread_pool_start(&pool, kWorkerThreads);
    Database db;
    db.pool = &pool;
    std::vector<struct pollfd> poll_args;
    DList idle_list;  // every connection, least recently active first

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

        // Sleep until there is IO, an idle connection runs out of time or
        // a key expires, whichever comes first.
        uint64_t before = monotonic_ms();
        int wait_ms = db_expiry_wait_ms(db, before);
        if (idle_timeout_ms > 0) {
            wait_ms = sooner(wait_ms, idle_wait_ms(&idle_list, before, idle_timeout_ms));
        }
        int rv = poll(poll_args.data(), (nfds_t)poll_args.size(), wait_ms);
        if (rv < 0 && errno == EINTR) {
            continue;
        }
        if (rv < 0) {
            die("poll");
        }
        uint64_t now = monotonic_ms();

        if (poll_args[0].revents) {
            if (Conn *conn = handle_accept(listen_fd, &db)) {
                if (fd2conn.size() <= (size_t)conn->fd) {
                    fd2conn.resize(conn->fd + 1);
                }
                fd2conn[conn->fd] = conn;
                idle_touch(&idle_list, conn, now);
            }
        }

        for (size_t i = 1; i < poll_args.size(); i++) {
            short ready = poll_args[i].revents;
            if (ready == 0) {
                continue;
            }
            Conn *conn = fd2conn[poll_args[i].fd];
            idle_touch(&idle_list, conn, now);
            if (ready & POLLIN) {
                handle_read(conn);
            }
            if (ready & POLLOUT) {
                handle_write(conn);
            }
            if ((ready & POLLERR) || conn->want_close) {
                conn_destroy(fd2conn, conn);
            }
        }

        // The idle list is ordered by expiry, so stop at the first
        // connection that still has time left.
        while (idle_timeout_ms > 0) {
            Conn *conn = idle_expired(&idle_list, now, idle_timeout_ms);
            if (!conn) {
                break;
            }
            fprintf(stderr, "closing idle connection (fd %d)\n", conn->fd);
            conn_destroy(fd2conn, conn);
        }

        // Active expiry. Lookups already hide expired keys; this frees the
        // ones nobody asks for again.
        db_expire_keys(db, now, kMaxExpiresPerPass);
    }
}
