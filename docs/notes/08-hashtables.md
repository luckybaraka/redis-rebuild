# 08. Hash tables

Book chapters:
- https://build-your-own.org/redis/08_hashtables.html
- https://build-your-own.org/redis/08b_hashtables_impl.html

## What I built

- [src/hashtable.cpp](../../src/hashtable.cpp): an intrusive chaining hash table
  that resizes a little at a time
- The keyspace in [src/commands.cpp](../../src/commands.cpp) now lives in it
  instead of `std::map`
- [bench/resize_latency.cpp](../../bench/resize_latency.cpp): worst-case insert
  latency against `std::unordered_map`

## Why not the standard library

Throughput is about the average case. Latency is about the worst case. A
normal hash table rehashes every key at once when it grows. With millions of
keys that is one insert taking a very long time, and since the server has one
thread, every client waits for it.

The benchmark shows it. 2 million inserts, each timed on its own:

| Table | p99.9 | Slowest insert |
|---|---|---|
| progressive HMap | 8.1 us | 0.1 ms |
| std::unordered_map | 3.5 us | 147.9 ms |

The standard table is fine almost all the time, then stops for about 150 ms
on the insert that triggers its last resize. The progressive table never
stalls. It pays for that with a higher p99.9, because every operation during a
resize does a little migration work.

## Design

Chaining. Each slot holds a linked list. A collision costs one extra node in a
chain rather than pushing keys into other slots as open addressing does, and
nodes never move in memory when the table resizes, so pointers to them stay
valid.

Power-of-two sizes. The slot is `hcode & mask`, which is cheaper than `%`.

Load factor of 8. Resizing starts when the average chain reaches 8 nodes.
Chaining degrades gently, so the table can be much fuller than an open
addressing table could be.

Progressive resizing. `HMap` holds two tables. When a resize starts, the
current table becomes `older` and a table twice the size becomes `newer`.
Inserts go to `newer`. Every lookup, insert and delete first moves a bounded
amount of work across from `older`, and lookups check both tables until
`older` is empty and freed. `calloc` on a large array gets zeroed pages lazily
from the OS, so even allocating the bigger table does not touch every slot.

## What I learned

Intrusive data structures. The table does not store keys or values. The caller
embeds an `HNode` (next pointer and cached hash) in its own struct, and
`container_of` gets back from the node to the struct by subtracting the
member's offset. The table never allocates per item, and one item can sit in
several structures at once. The sorted set in chapter 11 uses this to index
the same record by name and by score.

Pointer to pointer removes special cases. `h_lookup` returns the address of
whatever points at the match: either the slot in the array or the previous
node's `next`. Unlinking is then `*from = node->next` in both cases. The usual
"is this the head of the list?" branch disappears.

Cache the hash. Each node stores its hash, so comparing hashes first skips most
key comparisons, and moving a node to the bigger table needs no rehash.

Bound the work, not just the moves. The book counts only moved nodes toward
the per-call budget. After many deletes, the old table can be mostly empty
slots, and one call could walk a long run of them. I count empty slots toward
the budget too.

A benchmark says what the tests cannot. The unit tests prove the work per call
is bounded. The benchmark shows what that is worth in milliseconds, and also
shows the cost (a higher p99.9), which I would not have guessed.

## Tests

- [tests/test_hashtable.cpp](../../tests/test_hashtable.cpp): forced collisions
  (delete at front, middle, end of a chain), 200k random operations against
  `std::set` across several resizes, every key reachable mid-resize, no call
  moving more than the budget, deletes from the old table, `hm_foreach` over
  both tables, FNV-1a reference values.
- [tests/test_commands.cpp](../../tests/test_commands.cpp): 50k keys through the
  keyspace, half deleted, ASan checking for leaks.
- [tests/test_server.cpp](../../tests/test_server.cpp): 20k pipelined SETs
  through the real server, then every key read back.

## Known gaps

- FNV-1a is unseeded. Someone who controls key names could pick keys that all
  hash to one slot and turn lookups into a linked list scan (hash flooding).
  Real Redis uses SipHash with a random key per process.
- The table only grows. Deleting most keys leaves a large, mostly empty
  array. Redis shrinks its tables too.
