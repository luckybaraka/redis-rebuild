# redis-rebuild

A Redis-style in-memory key-value server written from scratch in C++,
following all 14 chapters of
[Build Your Own Redis with C/C++](https://build-your-own.org/redis/).
No dependencies beyond the C++ standard library and POSIX.

It supports strings, sorted sets and key expiry over a binary protocol, serves
many clients from one event loop thread, and keeps its worst-case latency
bounded: the hash table resizes incrementally, expiry runs in small batches,
and large values are freed on background threads.

Each chapter landed as a series of small, tested commits. What each step
taught me, including the mistakes, is in [docs/notes](docs/notes).

## Commands

| Command | Reply |
|---|---|
| `GET key` / `SET key value` / `DEL key` | value or nil / nil / count removed |
| `KEYS` / `DBSIZE` | every key / number of keys |
| `ZADD key score name` | 1 if added, 0 if the score was updated |
| `ZREM key name` / `ZSCORE key name` / `ZRANK key name` | 1 or 0 / score or nil / position or nil |
| `ZQUERY key score name offset limit` | name, score pairs from `(score, name)` onwards |
| `PEXPIRE key ms` / `PTTL key` / `PERSIST key` | 1 or 0 / ms left, -1, -2 / 1 or 0 |

## How it works

The server runs a single-threaded event loop on `poll()`. Every socket is
non-blocking, and each connection is a small state machine with an input and
an output buffer. Clients talk to it with length-prefixed binary frames (a
4-byte little-endian length, then the body, up to 32 MiB), and can pipeline
any number of requests on one connection.

Each request is a list of strings such as `set name lucky`. Each reply is
one typed value (nil, error, string, integer, double or array) in a
tag-length-value encoding.

A key holds either a string or a sorted set. Sorted sets are a hash table and
an AVL tree sharing the same nodes, so a member is found by name in O(1) and
ranges, offsets and ranks by score take O(log n).

Keys can expire. TTLs sit in a binary min-heap, and expired keys are removed
two ways, as in Redis: any lookup that finds one deletes it, and the event loop
deletes due keys in bounded batches so a mass expiry never stalls clients.

Connections that do no IO for too long are closed. Every connection has the
same timeout, so a plain linked list ordered by last activity is also ordered
by expiry, and `poll()` sleeps exactly until the next one is due.

Keys live in a hand-written hash table that resizes a little at a time, so
no single request pays for rehashing the whole keyspace.

Deleting a sorted set with more than 1000 members hands the members to a pool
of four worker threads, like `UNLINK` in Redis. The keyspace itself is only
ever touched by the event loop thread, so it needs no locks.

## Latency (`make bench`)

| What | Result |
|---|---|
| Slowest of 2M inserts, this hash table | 0.1 ms |
| Slowest of 2M inserts, `std::unordered_map` | 148 ms |
| DEL of a 1M-member sorted set, freed inline | 43 to 55 ms |
| DEL of a 1M-member sorted set, freed on the pool | 0.01 ms |

Measured on my machine; the point is the ratio, not the absolute numbers.

## Progress

| Chapter | Topic | Status |
|---|---|---|
| 1-2 | Redis overview, socket basics | done |
| 3 | TCP server and client | done |
| 4 | Request-response protocol | done |
| 5-6 | Event loop with non-blocking IO | done |
| 7 | Key-value server (GET, SET, DEL) | done |
| 8 | Hash tables with progressive resizing | done |
| 9 | Data serialization | done |
| 10 | AVL tree | done |
| 11 | Sorted set | done |
| 12 | Timers and idle timeouts | done |
| 13 | TTL with a heap | done |
| 14 | Thread pool | done |

## Requirements

- Linux (POSIX sockets)
- g++ or clang++ with C++17
- make

## Build and run

```sh
make
./build/server            # listens on port 1234, or pass a port (0 = any free one)
./build/server -i 30000   # close connections idle for 30 s (default 5 min, 0 = never)
./build/client set name lucky
./build/client get name   # "lucky"
./build/client keys       # 1) "name"
./build/client del name   # (integer) 1
./build/client get name   # (nil)
./build/client zadd board 10 alice
./build/client zadd board 20 bob
./build/client zquery board 0 "" 0 10   # alice 10, bob 20 in order
./build/client zrank board bob          # (integer) 1
./build/client pexpire name 60000       # expire in 60 s
./build/client pttl name                # ms left, -1 no TTL, -2 no key
./build/client -p 6000 get name   # talk to a server on another port
```

## Tests

```sh
make test   # unit tests, then an integration test against the real binaries
make asan   # the same suite built with AddressSanitizer and UBSan
make tsan   # the unit and end-to-end tests under ThreadSanitizer
make bench  # latency benchmarks
```

CI runs all three with gcc and clang on every push.

How the tests are built:

- Every data structure is checked against a standard library reference
  (`std::set`, `std::multiset`, `std::string`) over thousands of random
  operations, with its invariants verified after every step.
- The AVL tree is tested exhaustively: every insert and delete position for
  every size up to 100.
- Parsers get every truncated prefix of valid input plus 50k random inputs,
  under ASan.
- Time-dependent code takes the clock as a parameter, so unit tests use fake
  time and run instantly.
- End-to-end tests start the real server on a kernel-chosen port and drive it
  over TCP: pipelining, 100 concurrent clients, 16 MiB values, idle timeouts,
  key expiry in real time, a 10k-member leaderboard.
- Where it matters, the tests were checked against deliberately broken code
  to make sure they fail.

## Layout

```
src/
  net.cpp        read_full / write_all, non-blocking sockets
  protocol.cpp   framing, request parsing, response frames
  serialize.cpp  typed reply values (nil, error, string, int, double, array)
  buffer.cpp     FIFO byte buffer for connection IO
  hashtable.cpp  intrusive hash table with progressive resizing
  avl.cpp        intrusive AVL tree with subtree counts
  zset.cpp       sorted set: hash table and AVL tree over the same nodes
  heap.cpp       binary min-heap for key expiry times
  thread_pool.cpp worker threads for freeing large values
  commands.cpp   GET SET DEL KEYS DBSIZE, Z* commands, PEXPIRE PTTL PERSIST
  conn.cpp       per-connection state machine and idle tracking
  list.h         intrusive doubly linked list
  clock.h        monotonic clock
  server.cpp     poll() event loop with idle timeouts
  format.cpp     redis-cli style rendering of replies
  client.cpp     command-line client, like a tiny redis-cli
tests/
  check.h        small test helpers
  wire.h         send a command, read a reply (for socket tests)
  server_proc.h  start the real server on a free port, stop it
  test_*.cpp     unit tests, one binary each
  test_server.cpp end-to-end tests against the real server binary
  integration.sh starts the server and drives it with the client
bench/           benchmarks, run with make bench
docs/notes/      what each chapter taught me (start at docs/notes/README.md)
```
