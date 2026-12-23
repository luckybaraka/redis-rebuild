#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "net.h"
#include "protocol.h"

static const uint16_t kDefaultPort = 1234;

// Usage: client [port] [message...]
// Sends each message as its own request and prints every reply.
int main(int argc, char **argv) {
    uint16_t port = argc > 1 ? (uint16_t)atoi(argv[1]) : kDefaultPort;
    std::vector<std::string> messages(argv + (argc > 2 ? 2 : argc), argv + argc);
    if (messages.empty()) {
        messages = {"hello1", "hello2"};
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        die("socket");
    }

    struct sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
        die("connect");
    }

    // Send everything first, then read the replies. This is pipelining:
    // the server sees several requests at once and must answer each.
    for (const std::string &m : messages) {
        if (send_frame(fd, m.data(), m.size()) < 0) {
            fprintf(stderr, "could not send request (max %zu bytes)\n", kMaxMsg);
            close(fd);
            return 1;
        }
    }
    for (size_t i = 0; i < messages.size(); i++) {
        std::string reply;
        if (recv_frame(fd, reply) < 0) {
            fprintf(stderr, "%s\n", errno == 0 ? "server closed the connection"
                                               : strerror(errno));
            close(fd);
            return 1;
        }
        printf("server says: %s\n", reply.c_str());
    }
    close(fd);
    return 0;
}
