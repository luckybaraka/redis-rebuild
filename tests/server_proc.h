// Start and stop the real server binary from a test. The binary path
// comes from SERVER_BIN, set by the Makefile.
#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "net.h"

struct ServerProc {
    pid_t pid = -1;
    uint16_t port = 0;
};

// Start the server on port 0 so the kernel picks a free port, then read
// the chosen port from the "listening on port N" line on its stderr.
// Nothing to guess, so nothing can collide. extra_args go before the port.
static inline ServerProc start_server(const std::vector<std::string> &extra_args = {}) {
    const char *bin = getenv("SERVER_BIN");
    if (!bin) {
        bin = "build/server";
    }
    std::vector<std::string> args = {bin};
    args.insert(args.end(), extra_args.begin(), extra_args.end());
    args.push_back("0");

    int out[2];
    if (pipe(out) < 0) {
        die("pipe");
    }
    ServerProc srv;
    srv.pid = fork();
    if (srv.pid == 0) {
        dup2(out[1], STDERR_FILENO);
        close(out[0]);
        close(out[1]);
        std::vector<char *> argv;
        for (std::string &a : args) {
            argv.push_back(&a[0]);
        }
        argv.push_back(nullptr);
        execv(bin, argv.data());
        _exit(127);
    }
    close(out[1]);

    // fgets returns nullptr if the server exits before printing the line.
    FILE *log = fdopen(out[0], "r");
    char line[256];
    unsigned port = 0;
    while (fgets(line, sizeof(line), log)) {
        if (sscanf(line, "listening on port %u", &port) == 1) {
            break;
        }
        fputs(line, stderr);  // pass anything unexpected through
    }
    // Later log lines are not needed. The server ignores SIGPIPE, so its
    // writes to the closed pipe just fail quietly.
    fclose(log);
    if (port == 0) {
        fprintf(stderr, "server at %s did not start\n", bin);
        exit(1);
    }
    srv.port = (uint16_t)port;
    return srv;
}

static inline void stop_server(ServerProc &srv) {
    kill(srv.pid, SIGTERM);
    waitpid(srv.pid, nullptr, 0);
}

static inline bool server_alive(const ServerProc &srv) {
    return waitpid(srv.pid, nullptr, WNOHANG) == 0;
}

static inline int connect_or_die(const ServerProc &srv) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(srv.port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        die("connect");
    }
    return fd;
}
