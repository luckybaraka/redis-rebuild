# 12. Timers and idle timeouts

Book chapter: https://build-your-own.org/redis/12_timer.html

## What I built

- [src/list.h](../../src/list.h): an intrusive circular doubly linked list
- [src/clock.h](../../src/clock.h): milliseconds on the monotonic clock
- Idle tracking in [src/conn.cpp](../../src/conn.cpp) and the event loop:
  connections with no IO for a while are closed

```sh
./build/server -i 30000      # close connections idle for 30 s
./build/server -i 0          # never close idle connections
./build/server               # default: 5 minutes
```

## Why timeouts

A client can disappear without closing its connection: the process crashes,
a laptop goes to sleep, a NAT box forgets the mapping. From the server's side
the socket looks open forever. TCP keepalive notices eventually, but its
defaults are measured in hours. Every such connection holds a file descriptor
and two buffers. Enough of them and the server runs out of either.

## How it works

The event loop only ever blocks in one place, `poll()`, so that is the only
place a timer can live. Each pass:

1. Ask the idle list how long until the oldest connection expires, and pass
   that as the `poll()` timeout (or -1 if there are no connections).
2. After `poll()` returns, any connection with an event is moved to the back
   of the list with the current time.
3. Close connections from the front of the list until one still has time left.

The trick is the list. Every connection gets the same timeout, so sorting by
last activity is the same as sorting by expiry. Moving a connection to the back
when it is active keeps the list sorted with no extra work. The front is always
the next one due. A FIFO list does the job of a priority queue here, with O(1)
for everything. Chapter 13 needs a heap because cache TTLs differ per key.

## What I learned

Use the monotonic clock for durations. Wall-clock time can jump backwards or
forwards when NTP or an admin adjusts it. A timeout measured on it could fire
early or never. `CLOCK_MONOTONIC` only moves forward, and `poll()` uses it too.

A dummy head removes special cases. The list head is a node that points to
itself when empty. Inserting at the back and unlinking from anywhere are then
four pointer writes each, with no checks for empty list, head or tail.
Unlinking resets the node to point to itself, so unlinking twice is harmless,
which makes the close path simpler.

Write time-dependent logic as functions of time. `idle_wait_ms` and
`idle_expired` take `now` as an argument instead of reading the clock. The
unit tests drive them with made-up timestamps and run instantly. Only the
end-to-end test actually waits, against a server started with a 300 ms
timeout.

One teardown path. Closing a connection for an error, an EOF or a timeout
all go through `conn_destroy`, which closes the socket, clears the fd table
slot and unlinks it from the idle list. Two copies of that would eventually
drift apart and leave a freed connection in the list.

## A correction about day 5

During chapter 11 I recorded a "flaky" test run that left no log, and changed
the test harness to start the server on port 0 partly because of it. It was
not a flaky test. The test binaries print everything to stderr, and my gate
command piped one into `grep`, which saw nothing on stdout, exited 1, and
stopped the chain. The same thing happened again this chapter, which is how I
found it. The port 0 change is still worth having (three services on this
machine listen inside the old random port range), but the reason given in that
commit message was wrong. Gates now check exit codes only.

## Tests

- [tests/test_list.cpp](../../tests/test_list.cpp): order, unlink from the
  front, middle and back, double unlink, move to back.
- [tests/test_conn.cpp](../../tests/test_conn.cpp): poll wait with no
  connections, counting down to the oldest, expiry order, touch moving a
  connection to the back, clamping to `INT_MAX`.
- [tests/test_idle.cpp](../../tests/test_idle.cpp): against the real server
  with a 300 ms timeout. Idle client closed on time but not early, client
  stalled mid-request closed, client active every 100 ms kept, server keeps
  serving, `-i 0` disables it.

## Known gaps

- One timeout for everything. The book suggests a shorter timeout while a
  request is half received or a reply half sent. I left it out: a fixed
  deadline per request would also cut off slow but legitimate transfers of
  large values, and Redis handles that case with buffer limits instead.
- A client that trickles one byte at a time stays connected, since each byte
  counts as activity (a slowloris-style attack).
- Every pass still rebuilds the `poll()` array. `epoll` would avoid that.
