# 05. Concurrent IO models

Book chapter: https://build-your-own.org/redis/05_event_loop_intro.html

## The problem

The chapter 4 server serves one client at a time. While it waits on one slow
or idle client, everyone else waits in the accept queue. A server needs to
make progress on many connections at once.

## Options

| Model | How it works | Trade-off |
|---|---|---|
| Process per connection | `fork()` for each client | Simple, but heavy to create and isolate |
| Thread per connection | One thread per client, blocking IO | Simple code, but each thread has a stack and memory is hard to bound. Bad for many short connections |
| Event loop | One thread, non-blocking IO, a readiness API | Scales to many connections, but the code has to be written as a state machine |

Redis uses an event loop. Its commands are short and CPU-light, so one thread
is enough and there is no locking around the data.

## Non-blocking IO

With `O_NONBLOCK` set on a socket (via `fcntl`), calls that would wait return
`EAGAIN` instead:

- `read()` on an empty receive buffer
- `write()` on a full send buffer (or it writes what fits and returns the count)
- `accept()` with no pending connection

The application never sleeps inside an IO call. It sleeps in one place: the
readiness API.

## Readiness APIs

The loop asks the kernel which sockets are ready, handles only those, and asks
again.

- `select()`: limited to 1024 fds. Avoid.
- `poll()`: takes an array of `{fd, events}` and fills in `revents`. Simple, and
  what this project uses for now.
- `epoll` (Linux) and `kqueue` (BSD): the fd set lives in the kernel and is
  updated incrementally, so the cost does not grow with the number of idle
  connections. The right choice for real deployments.

None of these work for regular files. A disk file always reports ready even
when a read would block on the device, which is why disk IO usually goes to a
thread pool.

## The loop in pseudocode

```
while true:
    wait for readiness on all fds
    for each ready fd:
        listener  -> accept new connections
        readable  -> read what is there, process complete requests
        writable  -> write what is queued
```
