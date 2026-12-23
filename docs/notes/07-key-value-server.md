# 07. Key-value server

Book chapter: https://build-your-own.org/redis/07_basic_server.html

## What I built

- Request and response formats in [src/protocol.cpp](../../src/protocol.cpp)
- `GET`, `SET`, `DEL` in [src/commands.cpp](../../src/commands.cpp)
- A client that works like a tiny redis-cli:

```sh
./build/client set name lucky   # OK
./build/client get name         # lucky
./build/client del name         # OK
./build/client get name         # (nil)
```

## Formats

Requests are a list of strings, like argv. This sits inside the length-prefixed
frame from chapter 4.

```
+------+-----+------+-----+------+---
| nstr | len | str1 | len | str2 | ...
+------+-----+------+-----+------+---
```

Responses are a status code and data.

```
+--------+---------+
| status | data... |
+--------+---------+
```

| Status | Meaning |
|---|---|
| 0 `RES_OK` | Success, data is the value (or empty) |
| 1 `RES_ERR` | Data is an error message |
| 2 `RES_NX` | Key not found |

## What I learned

Protocols have layers. The frame from chapter 4 only says where a message
starts and ends. What is inside, a list of strings here, is a separate layer
with its own parser. Keeping them separate meant the event loop did not change
at all; only `try_one_request` gained two lines.

Length prefixes make binary data free. If the format used spaces or newlines
as separators, a value containing one would break it, and escaping would add
complexity. With lengths, keys and values can hold any byte, including NUL.
There is a test that stores and reads back `"k\0ey"`.

Every read in a parser needs a bounds check. `parse_request` takes lengths from
the client, so each one is checked against the bytes actually left before it
is used. It also rejects trailing bytes and caps the argument count. A
randomized test throws 50k broken inputs at it under AddressSanitizer to make
sure nothing reads past the end.

Avoiding the double copy needs a placeholder. The book builds a `Response`
struct and then serializes it, so a value is copied from the store into the
struct and again into the output buffer. That is the chapter's exercise. The
reply's length is not known until the value is written, so `begin_response`
appends a zeroed length field and remembers where it is, and `end_response`
writes the real length into it afterwards. The value goes from the store to
the output buffer in one copy.

Moving beats copying for SET. The parsed command already owns the value
string, so `SET` moves it into the map instead of copying it.

A command table beats a chain of ifs. Each entry has a name, an argument
count and a handler, so arity checking and error messages are written once.
Command names match case-insensitively, as in Redis.

## Tests

- [tests/test_commands.cpp](../../tests/test_commands.cpp): every command, missing
  keys, overwrite, binary keys and values, empty values, case-insensitive names,
  wrong arity, unknown commands. No sockets involved.
- [tests/test_protocol.cpp](../../tests/test_protocol.cpp): exact byte layout of
  requests and responses, every truncated prefix, trailing bytes, 4 GiB string
  length, random input.
- [tests/test_server.cpp](../../tests/test_server.cpp): SET, GET, DEL over TCP,
  a keyspace shared across connections, a 16 MiB value inside a pipeline.
- [tests/integration.sh](../../tests/integration.sh): drives the real client,
  plus a malformed request body.

## Known gaps

- The keyspace is a `std::map`, which is a balanced tree: O(log n) lookups and
  a node allocation per key. Chapter 8 replaces it with a hash table that
  resizes without long pauses.
- Responses only carry a status and a byte string. `GET` of an empty value and
  `SET` both print `OK` in the client. Chapter 9 adds typed values (nil,
  string, integer, array).
- `DEL` always returns OK. Real Redis returns how many keys were removed.
