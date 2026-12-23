# 06. Event loop

Book chapters:
- https://build-your-own.org/redis/06_event_loop_impl.html
- https://build-your-own.org/redis/06b_event_loop_more.html

## What I built

- [src/conn.cpp](../../src/conn.cpp): per-connection state and the read and
  write handlers
- [src/server.cpp](../../src/server.cpp): the `poll()` loop
- [src/buffer.cpp](../../src/buffer.cpp): a FIFO byte buffer
- The client now pipelines: it sends every request before reading replies

## Connection as a state machine

Each `Conn` holds:

- `incoming`: bytes read but not yet parsed into a request
- `outgoing`: replies not yet written
- `want_read`, `want_write`, `want_close`: what it needs next

The loop does not know anything about the protocol. It builds a `pollfd`
array from the flags, calls `poll()`, and dispatches. The handlers update the
flags. That split made it easy to unit test the handlers on a socketpair
without running the loop at all.

Requests are echoed back for now. Chapter 7 replaces the echo with real
commands.

## What I learned

The request handler must not assume one read equals one request. My first
version parsed one request per read, then switched to writing. A client that
sent three requests in one go got one reply and hung. Because TCP is a byte
stream, a read can contain half a request or ten of them. The fix is to keep
parsing until no complete frame is left. I wrote the failing test first; it
hung until the fix went in.

Pipelining is a good parser test. Sending several requests at once exposes any
code that relies on how many bytes a single `read()` returned. The book points
out this is why browsers gave up on HTTP pipelining: too many servers got it
wrong.

Messages bigger than the socket buffer need many loop passes. Raising the
limit to 32 MiB means a request arrives over many `read()` calls and its reply
leaves over many `write()` calls, with `poll()` in between. The end-to-end test
sends a 16 MiB message in the middle of a pipeline to cover that.

Optimistic writes save a syscall per request. In request-response traffic the
client is usually blocked waiting for the reply, so the socket is writable.
Writing straight from the read handler skips one trip through `poll()`. strace
shows the effect on a three-request pipeline:

```
poll([{fd=3, events=POLLIN}, {fd=4, events=POLLIN|POLLERR}], 2, -1) = 1
read(4, "\1\0\0\0a\1\0\0\0b\1\0\0\0c", 65536) = 15
write(4, "\1\0\0\0a\1\0\0\0b\1\0\0\0c", 15) = 15
```

Three requests in one read, three replies in one write, no POLLOUT round in
between. The catch is that the write can now hit `EAGAIN`, so the write
handler must treat that as "wait" rather than an error.

Removing bytes from the front of a `std::vector` is O(n). Doing it once per
pipelined request is O(n^2). `Buffer` keeps head and tail offsets so consuming
is just moving an offset. When the back fills up, it slides the data forward if
that copies no more than was already consumed (keeps it amortized), and grows
otherwise. This was the book's open exercise.

Measure before claiming a speedup. On loopback the new buffer made little
difference: 578 ms to 543 ms for 200k pipelined requests, and within noise for
32 MiB echoes. Reads are capped at 64 KiB, which already limited how much the
vector had to shift. The change is still worth having because it removes the
worst case, but it is not a performance win on these workloads.

The fd-indexed connection table works because the kernel always returns the
lowest free descriptor, so the vector stays dense.

## Tests

- [tests/test_conn.cpp](../../tests/test_conn.cpp): split frames, pipelined
  frames, oversized length, EOF, EAGAIN on read, short write then EAGAIN, a peer
  that disappears before the reply, and accept returning a non-blocking socket.
- [tests/test_buffer.cpp](../../tests/test_buffer.cpp): includes 20k random
  appends and consumes checked against a plain `std::string`.
- [tests/test_server.cpp](../../tests/test_server.cpp): starts the real server.
  16 MiB message inside a pipeline, 100 simultaneous clients answered in mixed
  order, oversized request, client leaving mid-request.
- [tests/integration.sh](../../tests/integration.sh): an idle connection no
  longer blocks other clients.

## Known gaps

- `poll()` rebuilds and scans the whole fd array every pass. Fine for hundreds
  of connections, wasteful for tens of thousands. `epoll` would fix it.
- A client can make the server buffer up to 32 MiB per connection. There is no
  global memory limit yet.
- Idle connections are never closed. Chapter 12 adds timeouts.
