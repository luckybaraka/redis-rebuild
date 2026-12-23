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

#include "format.h"
#include "net.h"
#include "protocol.h"
#include "serialize.h"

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

    std::string reply;
    Value value;
    if (recv_frame(fd, reply) < 0) {
        fprintf(stderr, "%s\n", errno == 0 ? "server closed the connection"
                                           : strerror(errno));
        return 1;
    }
    close(fd);
    if (parse_value((const uint8_t *)reply.data(), reply.size(), value) < 0) {
        fprintf(stderr, "malformed reply from server\n");
        return 1;
    }
    fputs(format_value(value).c_str(), stdout);
    return value.tag == TAG_ERR ? 1 : 0;
}
