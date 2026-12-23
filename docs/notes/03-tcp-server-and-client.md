# 03. TCP server and client

Book chapter: https://build-your-own.org/redis/03_hello_cs.html

## What I built

A blocking server that accepts one connection at a time, reads "hello" and
writes back "world". A client that connects, sends, reads and exits.

## What I learned

The server side of a socket goes through four calls in a fixed order:
`socket()` to get a file descriptor, `bind()` to attach it to an address,
`listen()` to let the kernel start accepting handshakes, and `accept()` to pull
a ready connection off the queue. The client only needs `socket()` and
`connect()`.

A listening socket and a connection socket are different things. The listening
fd never carries data. Each `accept()` returns a new fd for one peer.

Ports and addresses must be in network byte order (big-endian). `htons()` and
`htonl()` convert from host order. The book's client uses `ntohs()`, which gives
the same bytes on x86 but is the wrong direction, so I used `htons()`.

`SO_REUSEADDR` matters in practice. Without it, restarting the server right
after stopping it fails with `EADDRINUSE` because the old socket is still in
`TIME_WAIT`.

## Known gaps

A single `read()` is not guaranteed to return the whole message, and a single
`write()` is not guaranteed to send it all. TCP is a byte stream with no message
boundaries. Chapter 4 fixes this with a framing protocol.

## Try it

```sh
make
./build/server 1234 &
./build/client 1234
```
