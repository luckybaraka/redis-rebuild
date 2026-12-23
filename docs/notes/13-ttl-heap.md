# 13. Cache expiration with TTL

Book chapter: https://build-your-own.org/redis/13_heap.html

## What I built

- [src/heap.cpp](../../src/heap.cpp): a binary min-heap whose items keep their
  owners informed of where they are
- TTLs on keys, with `PEXPIRE`, `PTTL`, `PERSIST` and `DBSIZE`
- Expiry both on access (lazy) and from the event loop (active)

```
$ ./build/client set session abc
(nil)
$ ./build/client pexpire session 60000
(integer) 1
$ ./build/client pttl session
(integer) 59987
$ ./build/client persist session
(integer) 1
$ ./build/client pttl session
(integer) -1
```

| Command | Reply |
|---|---|
| `PEXPIRE key ms` | 1 if the key exists, 0 if not. 0 or less deletes the key now |
| `PTTL key` | ms left, -1 for no TTL, -2 for no key |
| `PERSIST key` | 1 if a TTL was removed, 0 otherwise |
| `DBSIZE` | number of keys in the table, including expired ones not yet deleted |

`SET` on an existing key drops its TTL, as in Redis.

## Why a heap this time

Idle timeouts in chapter 12 used a plain list because every connection had the
same timeout. TTLs differ per key, so insertion order is not expiry order.
The structure needs the soonest expiry quickly and cheap inserts and removals.

| Structure | Min | Insert | Remove any |
|---|---|---|---|
| Sorted list | O(1) | O(n) | O(1) with a pointer |
| AVL tree | O(log n) | O(log n) | O(log n) |
| Binary heap | O(1) | O(log n) | O(log n) with its index |

A heap is the usual answer. It lives in a flat array (children of `i` at
`2i+1` and `2i+2`), with no per-node allocation and good cache behaviour.

The catch is "remove any". A heap is not searchable, so each key has to know
where its item is. Every `HeapItem` holds a pointer back to the key's
`heap_idx`, and whenever the heap moves an item it writes the new position
there. Deleting from the middle fills the hole with the last item and lets it
sink or rise.

## Lazy and active expiry

Two mechanisms, like Redis:

- Lazy: every lookup checks the key's TTL. A key past it is deleted on the
  spot and reported missing. `KEYS` skips them too. This guarantees an
  expired key is never visible, however far behind the cleanup is.
- Active: the event loop deletes due keys from the top of the heap after
  handling IO. Without this, a key nobody reads again would sit in memory
  forever.

`poll()` now sleeps until the sooner of the next idle-connection deadline and
the next key expiry, so the server wakes for an expiry even with no IO.

Active expiry is capped at 2000 keys per pass. If a million keys expire at the
same moment, deleting them all at once would freeze every client for that
long. With the cap, the next `poll()` returns immediately (a key is still due),
so the work spreads over many short passes with IO handled in between. The
same idea as progressive rehashing in chapter 8: bound the work per step.

## What I learned

Back-pointers make a heap updatable. Without them, changing or removing a
key's TTL would mean searching the array.

Inject the clock. The database reads the time through a function pointer.
Unit tests swap in a fake clock and move it forward, so expiry tests run
instantly and never flake. Only `test_ttl` waits in real time, against the
real server.

You need an observable to test cleanup. Lazy expiry hides expired keys from
`GET` and `KEYS`, so those cannot tell whether active expiry ran. `DBSIZE`,
which counts the table like Redis does, can. Removing the cleanup from the
event loop makes those tests fail.

Check that a test tests what its name says. I wrote a test called "expiry
wakes an idle server". A mutation check showed it passed even with the wake-up
removed: connecting a new client woke the loop and ran the cleanup before the
query arrived. The other two tests already caught the missing wake-up (their
`DBSIZE` was answered before cleanup), so I deleted the misleading one rather
than keep a test that proves nothing.

## Tests

- [tests/test_heap.cpp](../../tests/test_heap.cpp): heap property and every
  back-pointer checked after each of 20k random operations; pops come out in
  order.
- [tests/test_commands.cpp](../../tests/test_commands.cpp): every TTL command
  with a fake clock, expired keys invisible to all commands, `SET` and
  `PERSIST` clearing TTLs, sorted sets expiring, batched cleanup.
- [tests/test_ttl.cpp](../../tests/test_ttl.cpp): real server, real time. Keys
  disappear without being read; 10k keys expiring together all go.
- [tests/integration.sh](../../tests/integration.sh): TTL commands through
  the client.

## Known gaps

- Only millisecond commands. `EXPIRE`/`TTL` in seconds and absolute times
  (`PEXPIREAT`) are easy additions.
- Redis samples random keys with TTLs instead of keeping a heap, which costs
  less memory per key. The heap is exact; sampling is approximate but cheaper.
- `DEL` and expiry of a huge sorted set free every member right away. Redis
  can hand that to a background thread (`UNLINK`), which is what chapter 14
  is about.
