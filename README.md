# redis-rebuild

A Redis-style key-value server written from scratch in C++, following the
chapters of [Build Your Own Redis with C/C++](https://build-your-own.org/redis/).

Each chapter lands as a series of small commits with tests. Notes on what each
step taught me live in [docs/notes](docs/notes).

## How it works

The server runs a single-threaded event loop on `poll()`. Every socket is
non-blocking, and each connection is a small state machine with an input and
an output buffer. Clients talk to it with length-prefixed binary frames (a
4-byte little-endian length, then the body, up to 32 MiB), and can pipeline
any number of requests on one connection.

## Progress

| Chapter | Topic | Status |
|---|---|---|
| 1-2 | Redis overview, socket basics | done |
| 3 | TCP server and client | done |
| 4 | Request-response protocol | done |
| 5-6 | Event loop with non-blocking IO | done |
| 7 | Key-value server (GET, SET, DEL) | next |
| 8 | Hash tables with progressive resizing | |
| 9 | Data serialization | |
| 10 | AVL tree | |
| 11 | Sorted set | |
| 12 | Timers and idle timeouts | |
| 13 | TTL with a heap | |
| 14 | Thread pool | |

## Requirements

- Linux (POSIX sockets)
- g++ or clang++ with C++17
- make

## Build and run

```sh
make
./build/server 1234          # port is optional, default 1234
./build/client 1234 hi there # pipelines "hi" and "there", prints both replies
```

## Tests

```sh
make test   # unit tests, then an integration test against the real binaries
make asan   # the same suite built with AddressSanitizer and UBSan
```

CI runs both with gcc and clang on every push.

## Layout

```
src/
  net.cpp        read_full / write_all, non-blocking sockets
  protocol.cpp   length-prefixed framing
  buffer.cpp     FIFO byte buffer for connection IO
  conn.cpp       per-connection state machine (read, parse, write)
  server.cpp     poll() event loop
  client.cpp     pipelining command-line client
tests/
  check.h        small test helpers
  test_*.cpp     unit tests, one binary each
  test_server.cpp end-to-end tests against the real server binary
  integration.sh starts the server and drives it with the client
docs/notes/      what each chapter taught me
```
