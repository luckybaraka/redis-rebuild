#include "protocol.h"

#include <string.h>

#include <vector>

#include "net.h"

int32_t send_frame(int fd, const char *data, size_t len) {
    if (len > kMaxMsg) {
        return -1;
    }
    // Header and body go out in one write. Sending a 4-byte header on its
    // own can stall on Nagle's algorithm waiting for an ACK.
    std::vector<char> wbuf(kHeaderSize + len);
    put_u32_le((uint8_t *)wbuf.data(), (uint32_t)len);
    memcpy(wbuf.data() + kHeaderSize, data, len);
    return write_all(fd, wbuf.data(), wbuf.size());
}

int32_t recv_frame(int fd, std::string &out) {
    char header[kHeaderSize];
    if (read_full(fd, header, kHeaderSize) < 0) {
        return -1;
    }
    uint32_t len = get_u32_le((const uint8_t *)header);
    if (len > kMaxMsg) {
        return -1;  // checked before reading so a bad length can't overrun us
    }
    out.resize(len);
    if (len > 0 && read_full(fd, &out[0], len) < 0) {
        return -1;
    }
    return 0;
}
