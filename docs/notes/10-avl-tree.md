# 10. Balanced binary tree

Book chapter: https://build-your-own.org/redis/10_avltree.html

## What I built

[src/avl.cpp](../../src/avl.cpp): an intrusive AVL tree. Callers embed an
`AVLNode` in their struct, do their own binary search to place a new node,
and call `avl_fix` to rebalance. `avl_del` unlinks any node.

## Why a tree

A hash table answers "what is the value for this key" and nothing else. The
sorted set in chapter 11 also needs "what comes after this score" and "give me
items 10 to 20 in order". That takes an ordered structure.

| Option | Notes |
|---|---|
| Sorted array | Fast to search, O(n) to insert |
| Plain BST | O(log n) on average, O(n) on sorted input (turns into a list) |
| AVL tree | Heights of the two subtrees differ by at most 1, so always O(log n) |
| Red-black tree | Looser balance, fewer rotations, used by `std::map` |
| Skip list | What real Redis uses for sorted sets |
| B-tree | Better for disks and caches, more code |

The book picks AVL because it is the simplest balanced tree to get right.

## How it works

Each node stores the height of its subtree. After an insert or delete, walk
from the changed node to the root, recomputing heights. Wherever one side is
two levels taller than the other, rotate.

```
      node              child
      /  \              /   \
     a   child   =>   node   c
         /  \         /  \
      inner  c       a  inner
```

A rotation changes which node is on top without breaking the ordering. If the
extra height is on the inner side (the right child's left subtree, say), one
rotation cannot fix it, so the child is rotated first to move the height to
the outside.

Deleting a node with two children: find its successor (the leftmost node of
the right subtree). The successor has no left child, so unlinking it is the
easy case. Then the successor takes the deleted node's place.

## What I learned

Intrusive again. The tree, like the hash table, only knows about links. It
does not compare keys; the caller does the search. That keeps the tree code
short and lets the sorted set put one record in a hash table and a tree at the
same time.

Parent pointers make updates local. Each node knows its parent, so fixing up
after an insert walks upward without needing a stack. The cost is more
pointers to keep correct during rotations.

Read state after it may have changed. In the two-children delete, unlinking
the successor rebalances the tree, and that can rotate the very node being
deleted. Its links have to be copied after that step, not before.

Test invariants, not examples. The verifier checks every property of the tree
(parent links, stored heights, balance, ordering) and compares an in-order walk
with `std::multiset`. Then the tests go exhaustive: for every tree size up to
100, delete each position and insert into each position. That covers every
rotation case at every depth in a fraction of a second.

Check that the tests can fail. I broke the code on purpose twice (removed the
inner rotation, removed one parent pointer update). Both times the tests
failed. A test suite that has never been seen failing has not proven much.

## Tests

[tests/test_avl.cpp](../../tests/test_avl.cpp): sorted, reverse, zig-zag,
duplicate and random inserts; height stays under 1.44 log2(n) for sorted
input; leaf, root and two-child deletes; every-position insert and delete for
sizes up to 100; 5000 random operations verified after every step.

## Also fixed this session

One sanitizer run had every integration check fail at once. The test ports
were picked from 20000 to 39999, which overlaps Linux's ephemeral port range
(32768 and up), so right after a test that opens hundreds of connections the
server could find its port taken. Ports now come from below that range, and
the script prints the server's log and stops if it does not start.

## Known gaps

- No rank or offset queries yet ("what is the 10th item"). Chapter 11 adds a
  subtree size to each node for that.
- Deletion walks back to the root even when heights stop changing. An early
  exit would save work but makes the code harder to follow.
