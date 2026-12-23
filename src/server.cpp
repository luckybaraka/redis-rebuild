#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>

#include "net.h"
#include "protocol.h"

static const uint16_t kDefaultPort = 1234;

// Serve requests on one connection until the client leaves or misbehaves.
static void serve_connection(int conn_fd) {
    std::string request;
    while (true) {
        if (recv_frame(conn_fd, request) < 0) {
            if (errno == 0) {
                fprintf(stderr, "client closed the connection\n");
            } else {
                perror("recv_frame");
            }
            return;
        }
        fprintf(stderr, "client says: %s\n", request.c_str());

        const char reply[] = "world";
        if (send_frame(conn_fd, reply, sizeof(reply) - 1) < 0) {
            perror("send_frame");
            return;
        }
    }
}

int main(int argc, char **argv) {
    uint16_t port = argc > 1 ? (uint16_t)atoi(argv[1]) : kDefaultPort;

    // A client that disconnects mid-reply should end its connection, not
    // the whole process.
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        die("socket");
    }

    // Lets a restarted server bind to the same port right away instead of
    // waiting for the old socket to leave TIME_WAIT.
    int on = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    struct sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(listen_fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
        die("bind");
    }
    if (listen(listen_fd, SOMAXCONN) < 0) {
        die("listen");
    }
    fprintf(stderr, "listening on port %u\n", port);

    while (true) {
        struct sockaddr_in peer = {};
        socklen_t peer_len = sizeof(peer);
        int conn_fd = accept(listen_fd, (struct sockaddr *)&peer, &peer_len);
        if (conn_fd < 0) {
            continue;
        }
        serve_connection(conn_fd);
        close(conn_fd);
    }
}
