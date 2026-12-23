#pragma once

#include <stddef.h>
#include <stdint.h>

#include "buffer.h"
#include "commands.h"
#include "list.h"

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

    uint64_t last_active_ms = 0;
    DList idle_node;  // position in the server's idle list
};

// Accept a pending connection, make it non-blocking and wrap it in a Conn
// that serves commands against db. Returns nullptr if accept fails.
Conn *handle_accept(int listen_fd, Database *db);

// Called when the socket is readable or writable. Neither call blocks.
void handle_read(Conn *conn);
void handle_write(Conn *conn);

// Idle timeouts. Every connection has the same timeout, so ordering the
// list by last activity also orders it by expiry: the front is always the
// next one due. Touching a connection moves it to the back.
void idle_touch(DList *idle_list, Conn *conn, uint64_t now_ms);

// How long poll() may sleep before the oldest connection is due: -1 when
// there are no connections, 0 when one is already overdue.
int idle_wait_ms(const DList *idle_list, uint64_t now_ms, uint64_t timeout_ms);

// The oldest connection if it has been idle for at least timeout_ms,
// otherwise nullptr. Call repeatedly to collect every expired one.
Conn *idle_expired(const DList *idle_list, uint64_t now_ms, uint64_t timeout_ms);
