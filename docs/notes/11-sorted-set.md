# 11. Sorted set

Book chapter: https://build-your-own.org/redis/11_sortedset.html

## What I built

- [src/zset.cpp](../../src/zset.cpp): a sorted set made of the hash table and
  the AVL tree from the last two chapters
- Subtree counts in the AVL tree, for offset and rank queries in O(log n)
- Typed keys (string or sorted set) and five commands

```
$ ./build/client zadd board 10 alice
(integer) 1
$ ./build/client zadd board 20 bob
(integer) 1
$ ./build/client zquery board 0 "" 0 10
1) "alice"
2) (double) 10
3) "bob"
4) (double) 20
$ ./build/client zrank board bob
(integer) 1
$ ./build/client get board
(error) key holds the wrong kind of value
```

| Command | Reply |
|---|---|
| `ZADD key score name` | 1 if added, 0 if the score was updated |
| `ZREM key name` | 1 if removed, 0 if absent |
| `ZSCORE key name` | score, or nil |
| `ZRANK key name` | zero-based position, or nil |
| `ZQUERY key score name offset limit` | up to `limit` members from the first at or after `(score, name)`, moved by `offset`, as name, score pairs |

## How it fits together

Each member is one `ZNode` with an `HNode` and an `AVLNode` inside it. The hash
table answers "what is alice's score" in O(1). The tree keeps members ordered
by (score, name) and answers range queries. Because both structures are
intrusive, the member is stored once and sits in both indexes. This is the
payoff for writing them that way.

Ties on score are broken by name, so the order is total and two members never
compare equal.

`ZQUERY` is three steps: `zset_seekge` finds the first member at or after the
given (score, name), `znode_offset` moves from there, and the loop walks forward
one member at a time until the limit.

## Rank queries with subtree counts

Each tree node now also stores how many nodes are in its subtree, updated in
the same place as the height. With that:

- `avl_offset(node, k)` finds the member k places away by going down into a
  child when the target is inside it, and up otherwise, without visiting the
  members in between. O(log n) instead of O(k).
- `avl_rank(node)` adds up the left-side counts on the way to the root.

That made `ZRANK` (one of the chapter's exercises) a ten-line command.

## What I learned

Two indexes, one record. Real databases do the same thing with a primary key
and secondary indexes. The rule is that every write has to update all of
them: changing a score means taking the node out of the tree and reinserting
it, while the hash table entry stays where it is.

Augmenting a tree is cheap when the update is local. A subtree count only
depends on the two children, so it can be recomputed wherever the height is,
including inside rotations. Any value with that property can be added the same
way.

Pagination by seek beats pagination by offset. The leaderboard test pages
through 10k members by seeking past the last (score, name) it saw, which stays
O(log n) per page. A large offset from the start would also be O(log n) here
thanks to the counts, but in most databases it means scanning and discarding
rows.

Parse numbers strictly. `strtod` happily reads `1.5x` as 1.5 and stops. The
parser checks the whole argument was consumed, and rejects NaN, because NaN is
not ordered and would break the tree.

Printing doubles is harder than it looks. `%.17g` shows `1.1` as
`1.1000000000000001`. The client now tries increasing precision until the text
parses back to the identical value, and a test checks that for 100k random
doubles.

Follow the real system where it matters. Two choices differ from the book on
purpose: a set whose last member is removed is deleted (so empty keys do not
pile up), and `SET` replaces a key of any type, both as Redis does.

## Also fixed this session

A gate run failed once and left no log because the output was piped into
`grep -q`. Random test ports were still fragile (three services on this machine
listen inside the range), so the server now accepts port 0, asks the kernel
which port it got, and prints it. Both test harnesses read the port from that
line. Logs from every gate run are saved now.

## Tests

- [tests/test_avl.cpp](../../tests/test_avl.cpp): every offset from every node
  in trees up to 60 nodes, rank of every node, counts checked by the verifier.
- [tests/test_zset.cpp](../../tests/test_zset.cpp): updates, tie ordering,
  seeks, offsets, 20k random operations against a `std::set`.
- [tests/test_commands.cpp](../../tests/test_commands.cpp): each command, bad
  scores, type errors, empty sets deleted, `ZQUERY` edge cases.
- [tests/test_format.cpp](../../tests/test_format.cpp): shortest double output.
- [tests/test_server.cpp](../../tests/test_server.cpp): a 10k-member
  leaderboard paged through 100 at a time.

## Known gaps

- Real Redis uses a skip list for sorted sets, and for small sets a compact
  list (listpack) that saves a lot of memory.
- No reverse queries (`ZREVRANGE`) or `ZCOUNT`. Both are listed as exercises.
- `ZADD` takes one member per call; Redis takes many and supports flags like
  `NX`, `XX` and `INCR`.
- An `Entry` carries both a string and a `ZSet` field. A union would save a
  few dozen bytes per key.
