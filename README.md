# redis-rebuild

A Redis-style key-value server written from scratch in C++, following the
chapters of [Build Your Own Redis with C/C++](https://build-your-own.org/redis/).

Each chapter lands as a series of small commits with tests. Notes on what each
step taught me live in [docs/notes](docs/notes).

## Progress

| Chapter | Topic | Status |
|---|---|---|
| 1-2 | Redis overview, socket basics | done |
| 3 | TCP server and client | done |
| 4 | Request-response protocol | done |
| 5-6 | Event loop with non-blocking IO | next |
| 7 | Key-value server (GET, SET, DEL) | |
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
./build/client 1234 hi there # sends "hi" and "there" as two requests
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
  net.cpp        read_full / write_all, loops over partial IO
  protocol.cpp   length-prefixed framing
  server.cpp     server entry point
  client.cpp     client entry point
tests/
  check.h        small test helpers
  test_*.cpp     unit tests, one binary each
  integration.sh starts the server and drives it with the client
docs/notes/      what each chapter taught me
```
