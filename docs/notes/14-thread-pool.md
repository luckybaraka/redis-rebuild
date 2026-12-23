# 14. Thread pool

Book chapter: https://build-your-own.org/redis/14_thread.html

## What I built

- [src/thread_pool.cpp](../../src/thread_pool.cpp): a fixed set of worker
  threads fed from a mutex-protected queue, with a clean shutdown
- Large sorted sets (over 1000 members) are freed on the workers when they are
  deleted, expire or are overwritten by `SET`
- `make tsan`: the test suite under ThreadSanitizer, also run in CI

## Why threads, and only here

The event loop assumes every step is short. Most are: a hash lookup, a few
tree operations. Freeing a sorted set is not. Every member is its own
allocation, so deleting a million-member set means a million frees, and while
that runs no client gets an answer.

`make bench` measures what the caller waits for when deleting a 1M-member set:

| | Event loop blocked for |
|---|---|
| Inline | 43 to 55 ms |
| Thread pool | 0.01 ms |

Redis does the same thing with `UNLINK` and lazy freeing: unlink the key at
once, free the memory in the background.

Everything else stays on the event loop thread. The keyspace is never touched
by two threads, so it still needs no locks. The only shared state is the job
queue.

## How it works

Producer and consumers. The event loop pushes a job (a function and an
argument) onto a deque under a mutex and signals a condition variable. Each
worker waits on that condition variable, pops a job, releases the lock and
runs the job. Running outside the lock means a slow job never holds up the
producer.

The worker waits in a loop rather than with a single `if`, because a wakeup can
be spurious or another worker can take the job first.

What gets handed off is the `ZSet`, not the whole entry. `ZSet` is just a root
pointer and a hash table header, so copying it into a new allocation takes
over all the members and leaves the entry with an empty set. That made every
path that drops a sorted set (`DEL`, expiry, `SET` over it) benefit from one
helper.

Small sets are freed inline. Handing work to another thread costs a lock and
possibly a context switch, which is more than freeing a few nodes.

Unlike the book, the pool can stop: set a flag, wake everyone, join. Queued
jobs are finished first, because a dropped free is a leak. That also lets the
tests stop the pool and have ASan confirm every member was freed.

## What I learned

Ownership has to move in one direction. Once a set is queued, the event loop
must never touch it again; the worker owns it. Making the handoff a copy into
a fresh allocation keeps that obvious.

Sanitizers need proof too. I checked each tool can actually fail:

- Making the worker skip the free: ASan reports 11k leaked allocations.
- Removing the queue lock: TSan reports a data race in the deque.
- Removing the queue lock with the real server: at first the test still
  passed, because the server's race report went to a pipe the test had stopped
  reading. `halt_on_error=1` now makes the server exit on the first race, and
  the test fails. My earlier commit had claimed this was covered before it
  was.

ThreadSanitizer found a real race on its first run, in my test harness: two
tests call `CHECK` from a helper thread, and the counters were plain `int`s.
They are atomic now.

TSan and new kernels do not get along. On Linux 6.x with high address space
randomization, TSan aborts with "unexpected memory mapping". Running each test
under `setarch -R` turns randomization off for that one process.

Measure what you claim. The pool does not make deletion cheaper, it moves the
work. The worker still spends tens of milliseconds freeing, and it can contend
with the event loop for malloc's locks while it does. The win is in how long
clients wait, not in total CPU.

## Also fixed this session

`git add -A` picked up two ThreadSanitizer test binaries (3 MB) because
`build-tsan/` was not in `.gitignore` yet. The commit had not been pushed, so I
rebuilt it without them rather than add a removal commit and leave the
binaries in the history forever.

## Tests

- [tests/test_thread_pool.cpp](../../tests/test_thread_pool.cpp): 10k jobs all
  run, stop drains the queue, jobs run on more than one worker and never on the
  caller, stopping an idle pool.
- [tests/test_commands.cpp](../../tests/test_commands.cpp): `DEL`, `SET` and
  expiry of large sets with a pool, leak-checked by ASan.
- [tests/test_server.cpp](../../tests/test_server.cpp): deleting and
  overwriting a 20k-member set on the real server, under TSan in `make tsan`.

## Known gaps

- Only sorted sets are freed in the background. A huge string value is one
  allocation and frees quickly, so it does not need it.
- The pool is fixed at four threads.
- The book's other exercises (a bounded queue, returning results to the event
  loop through a pipe) are not done; nothing here needs a result back.
