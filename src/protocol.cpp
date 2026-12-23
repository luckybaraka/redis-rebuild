#include "protocol.h"

#include <string.h>

#include <vector>

#include "net.h"
#include "serialize.h"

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

// Read helpers for parse_request. Each one checks there is enough data
// left, then moves cur past what it read.
static bool read_u32(const uint8_t *&cur, const uint8_t *end, uint32_t &out) {
    if ((size_t)(end - cur) < 4) {
        return false;
    }
    out = get_u32_le(cur);
    cur += 4;
    return true;
}

static bool read_str(const uint8_t *&cur, const uint8_t *end, size_t n, std::string &out) {
    if ((size_t)(end - cur) < n) {
        return false;
    }
    out.assign((const char *)cur, n);
    cur += n;
    return true;
}

int32_t parse_request(const uint8_t *data, size_t size, std::vector<std::string> &cmd) {
    const uint8_t *end = data + size;
    uint32_t nstr = 0;
    if (!read_u32(data, end, nstr) || nstr > kMaxArgs) {
        return -1;
    }
    cmd.clear();
    while (cmd.size() < nstr) {
        uint32_t len = 0;
        if (!read_u32(data, end, len)) {
            return -1;
        }
        cmd.emplace_back();
        if (!read_str(data, end, len, cmd.back())) {
            return -1;
        }
    }
    if (data != end) {
        return -1;  // trailing garbage
    }
    return 0;
}

static void append_u32(std::string &out, uint32_t v) {
    uint8_t bytes[4];
    put_u32_le(bytes, v);
    out.append((const char *)bytes, 4);
}

void encode_request(const std::vector<std::string> &cmd, std::string &out) {
    append_u32(out, (uint32_t)cmd.size());
    for (const std::string &s : cmd) {
        append_u32(out, (uint32_t)s.size());
        out.append(s);
    }
}

size_t begin_response(Buffer &out) {
    size_t start = out.size();
    uint8_t header[kHeaderSize] = {};  // filled in by end_response
    out.append(header, kHeaderSize);
    return start;
}

void end_response(Buffer &out, size_t start) {
    size_t len = out.size() - start - kHeaderSize;
    if (len > kMaxMsg) {
        // The client would refuse a frame this big. Swap the reply for an
        // error so the connection stays usable.
        out.truncate(start + kHeaderSize);
        out_err(out, ERR_TOO_BIG, "response is too big");
        len = out.size() - start - kHeaderSize;
    }
    put_u32_le(out.data() + start, (uint32_t)len);
}
