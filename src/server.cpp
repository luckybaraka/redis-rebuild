#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static const uint16_t kDefaultPort = 1234;

static void die(const char *what) {
    fprintf(stderr, "[%d] %s: %s\n", errno, what, strerror(errno));
    exit(1);
}

static void handle_client(int conn_fd) {
    char rbuf[64] = {};
    ssize_t n = read(conn_fd, rbuf, sizeof(rbuf) - 1);
    if (n < 0) {
        perror("read");
        return;
    }
    fprintf(stderr, "client says: %s\n", rbuf);

    const char reply[] = "world";
    if (write(conn_fd, reply, strlen(reply)) < 0) {
        perror("write");
    }
}

int main(int argc, char **argv) {
    uint16_t port = argc > 1 ? (uint16_t)atoi(argv[1]) : kDefaultPort;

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
        handle_client(conn_fd);
        close(conn_fd);
    }
}
