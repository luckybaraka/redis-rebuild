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

static void usage() {
    fprintf(stderr, "usage: client [-p port] command [args...]\n"
                    "  e.g. client set name lucky\n"
                    "       client get name\n");
    exit(2);
}

int main(int argc, char **argv) {
    uint16_t port = kDefaultPort;
    int first = 1;
    if (argc > 2 && strcmp(argv[1], "-p") == 0) {
        port = (uint16_t)atoi(argv[2]);
        first = 3;
    }
    if (first >= argc) {
        usage();
    }
    std::vector<std::string> cmd(argv + first, argv + argc);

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

    std::string body;
    encode_request(cmd, body);
    if (send_frame(fd, body.data(), body.size()) < 0) {
        fprintf(stderr, "could not send request (max %zu bytes)\n", kMaxMsg);
        return 1;
    }

    std::string reply, data;
    uint32_t status = 0;
    if (recv_frame(fd, reply) < 0 || parse_response(reply, status, data) < 0) {
        fprintf(stderr, "%s\n", errno == 0 ? "server closed the connection"
                                           : strerror(errno));
        return 1;
    }
    close(fd);

    switch (status) {
    case RES_OK:
        printf("%s\n", data.empty() ? "OK" : data.c_str());
        return 0;
    case RES_NX:
        printf("(nil)\n");
        return 0;
    case RES_ERR:
        printf("(error) %s\n", data.c_str());
        return 1;
    default:
        printf("(unknown status %u) %s\n", status, data.c_str());
        return 1;
    }
}
