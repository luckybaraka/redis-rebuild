// Client-side helpers shared by tests that talk to a server over a socket.
#pragma once

#include <string>
#include <vector>

#include "protocol.h"
#include "serialize.h"

static inline int32_t send_cmd(int fd, const std::vector<std::string> &cmd) {
    std::string body;
    encode_request(cmd, body);
    return send_frame(fd, body.data(), body.size());
}

// Returns false if the connection closed or the reply was malformed.
static inline bool recv_reply(int fd, Value &v) {
    std::string body;
    return recv_frame(fd, body) == 0 &&
           parse_value((const uint8_t *)body.data(), body.size(), v) == 0;
}
