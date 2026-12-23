#pragma once

#include <stddef.h>
#include <stdint.h>

#include <vector>

// State for one client connection in the event loop. The want_* flags
// tell the loop what to poll for next.
struct Conn {
    int fd = -1;
    bool want_read = false;
    bool want_write = false;
    bool want_close = false;
    std::vector<uint8_t> incoming;  // bytes read but not yet parsed
    std::vector<uint8_t> outgoing;  // replies waiting to be written
};

// Accept a pending connection, make it non-blocking and wrap it in a Conn.
// Returns nullptr if accept fails.
Conn *handle_accept(int listen_fd);

// Called when the socket is readable or writable. Neither call blocks.
void handle_read(Conn *conn);
void handle_write(Conn *conn);
