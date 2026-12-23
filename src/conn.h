#pragma once

#include <stddef.h>
#include <stdint.h>

#include "buffer.h"
#include "commands.h"

// State for one client connection in the event loop. The want_* flags
// tell the loop what to poll for next.
struct Conn {
    int fd = -1;
    Database *db = nullptr;
    bool want_read = false;
    bool want_write = false;
    bool want_close = false;
    Buffer incoming;  // bytes read but not yet parsed
    Buffer outgoing;  // replies waiting to be written
};

// Accept a pending connection, make it non-blocking and wrap it in a Conn
// that serves commands against db. Returns nullptr if accept fails.
Conn *handle_accept(int listen_fd, Database *db);

// Called when the socket is readable or writable. Neither call blocks.
void handle_read(Conn *conn);
void handle_write(Conn *conn);
