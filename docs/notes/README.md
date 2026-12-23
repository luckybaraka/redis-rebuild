# Notes

What each chapter of [Build Your Own Redis](https://build-your-own.org/redis/)
taught me while building this project, with the decisions I made and the
mistakes I fixed along the way.

| Notes | Topic |
|---|---|
| [01-02](01-02-redis-and-sockets.md) | What Redis is, how sockets behave |
| [03](03-tcp-server-and-client.md) | TCP server and client |
| [04](04-request-response-protocol.md) | Framing, partial IO, EINTR, SIGPIPE |
| [05](05-concurrent-io-models.md) | Threads versus an event loop |
| [06](06-event-loop.md) | poll() event loop, pipelining, buffers |
| [07](07-key-value-server.md) | Commands, protocol layers, single-copy replies |
| [08](08-hashtables.md) | Intrusive hash table with progressive resizing |
| [09](09-serialization.md) | Typed replies, decoding untrusted input |
| [10](10-avl-tree.md) | AVL tree and invariant-based testing |
| [11](11-sorted-set.md) | Sorted set, rank queries |
| [12](12-timers.md) | Idle timeouts with a linked list |
| [13](13-ttl-heap.md) | Key expiry with a heap |
| [14](14-thread-pool.md) | Thread pool for freeing large values |
