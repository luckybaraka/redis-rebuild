# 01-02. What Redis is, and socket basics

Book chapters:
- https://build-your-own.org/redis/01_intro_redis.html
- https://build-your-own.org/redis/02_intro_sockets.html

## Redis in one paragraph

Redis is an in-memory key-value store that clients reach over TCP. It keeps all
data in RAM, which is why it is fast, and it handles many clients with a single
thread and an event loop rather than a thread per client. The commands are
small (`GET`, `SET`, `DEL`, `ZADD`, `EXPIRE`) but behind them sit real data
structures: hash tables, sorted sets backed by balanced trees, and a heap for
expiry. Rebuilding it is a tour of networking, data structures and concurrency
in one project.

## Sockets

A socket is a file descriptor that refers to a network connection. Once you
have one, `read()` and `write()` work on it like on a file, but the semantics
are different:

- TCP gives you a byte stream, not messages. Two `write()` calls on one side can
  arrive as one `read()` on the other, or one `write()` can arrive in pieces.
  Any protocol on top of TCP has to mark where messages start and end.
- Reads and writes can be partial without being errors.
- The kernel does the handshakes and buffering. The application only sees a
  queue of ready connections (`accept()`) and per-connection buffers.

There are two kinds of socket on a server: the listening socket, which only
produces new connections, and one connected socket per client.

## Layers worth keeping straight

| Layer | Role here |
|---|---|
| IP | Moves packets between hosts |
| TCP | Turns packets into a reliable, ordered byte stream |
| Our protocol | Splits the byte stream into requests and replies |
| Redis commands | What the requests mean |
