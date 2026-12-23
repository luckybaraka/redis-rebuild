#include "protocol.h"

#include <string.h>

#include "net.h"

// Explicit byte shuffling so the format does not depend on the host's
// endianness.
static void put_u32_le(char *dst, uint32_t v) {
    dst[0] = (char)(v & 0xff);
    dst[1] = (char)((v >> 8) & 0xff);
    dst[2] = (char)((v >> 16) & 0xff);
    dst[3] = (char)((v >> 24) & 0xff);
}

static uint32_t get_u32_le(const char *src) {
    const unsigned char *p = (const unsigned char *)src;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

int32_t send_frame(int fd, const char *data, size_t len) {
    if (len > kMaxMsg) {
        return -1;
    }
    // One buffer, one write_all, so the header and body leave together.
    char wbuf[kHeaderSize + kMaxMsg];
    put_u32_le(wbuf, (uint32_t)len);
    memcpy(wbuf + kHeaderSize, data, len);
    return write_all(fd, wbuf, kHeaderSize + len);
}

int32_t recv_frame(int fd, std::string &out) {
    char header[kHeaderSize];
    if (read_full(fd, header, kHeaderSize) < 0) {
        return -1;
    }
    uint32_t len = get_u32_le(header);
    if (len > kMaxMsg) {
        return -1;  // checked before reading so a bad length can't overrun us
    }
    out.resize(len);
    if (len > 0 && read_full(fd, &out[0], len) < 0) {
        return -1;
    }
    return 0;
}
