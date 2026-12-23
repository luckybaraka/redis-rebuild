# 04. Request-response protocol

Book chapter: https://build-your-own.org/redis/04_proto.html

## What I built

- `read_full` and `write_all` in [src/net.cpp](../../src/net.cpp)
- `send_frame` and `recv_frame` in [src/protocol.cpp](../../src/protocol.cpp)
- A server that answers every request on a connection until the client leaves
- A client that sends each argument as its own request

## The wire format

```
+-----+------+-----+------+---
| len | msg1 | len | msg2 | ...
+-----+------+-----+------+---
  4B            4B
```

`len` is a 32-bit little-endian integer. Messages are capped at 4096 bytes.

## What I learned

Partial reads and writes are normal on sockets. On a regular file a short read
means EOF. On a socket it just means that is what has arrived so far. Every
read and write has to sit in a loop.

A length prefix is the simplest way to put message boundaries on a stream. The
reader takes 4 bytes, learns the size, then takes exactly that many more. It
also makes pipelining possible: a client can send several requests in a row
and the server will still split them correctly.

Check the length before using it. A peer can claim any length it likes. If the
server trusted it and allocated or read that much, one bad packet could exhaust
memory. `recv_frame` rejects anything over the limit before reading the body.

Telling EOF from an error takes care. `read()` returns 0 on EOF and -1 on
error, but `errno` is only meaningful after a failure and a successful call does
not reset it. Setting `errno = 0` before the loop means callers can check it
afterwards to see which case they hit.

EINTR is not a real failure. If a signal arrives while `read()` is blocked, the
call returns -1 with `errno == EINTR`. The right response is to retry. The book
leaves this as an exercise; both helpers handle it and there is a test that
sends a real signal during a blocked read. For writes, a signal that arrives
after some bytes were sent makes `write()` return the partial count instead of
failing, so the normal loop already covers it.

SIGPIPE will kill a server by default. Writing to a socket whose peer has
closed raises SIGPIPE, and the default action ends the process. Servers ignore
it and handle the `EPIPE` error from `write()` instead.

Byte order belongs to the format, not the machine. The book copies the length
with `memcpy` and assumes a little-endian host. I encode the four bytes by hand
so the format stays the same on any CPU.

## Tests

- [tests/test_net.cpp](../../tests/test_net.cpp): split writes, a 4 MiB
  payload larger than the socket buffer, EOF mid-read, EPIPE, EINTR.
- [tests/test_protocol.cpp](../../tests/test_protocol.cpp): header byte order,
  size limit on both sides, empty messages, pipelined frames, EOF before and
  inside a frame.
- [tests/integration.sh](../../tests/integration.sh): runs the real server and
  client, and checks the server survives a client sending a huge length or half
  a header.

## Known gaps

The server still handles one client at a time. While it waits on one
connection, every other client is stuck in the accept queue. Chapters 5 and 6
replace the blocking loop with an event loop.

## Exercise I skipped

Implementing the real Redis protocol (RESP). The book suggests not spending
long on it here because the event loop chapter rewrites the IO code anyway.
