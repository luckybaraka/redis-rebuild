// Client-side helpers shared by tests that talk to a server over a socket.
#pragma once

#include <string>
#include <vector>

#include "protocol.h"

struct Reply {
    uint32_t status = 0xffffffff;
    std::string data;
};

static inline int32_t send_cmd(int fd, const std::vector<std::string> &cmd) {
    std::string body;
    encode_request(cmd, body);
    return send_frame(fd, body.data(), body.size());
}

// Returns false if the connection closed or the reply was malformed.
static inline bool recv_reply(int fd, Reply &r) {
    std::string body;
    return recv_frame(fd, body) == 0 && parse_response(body, r.status, r.data) == 0;
}
