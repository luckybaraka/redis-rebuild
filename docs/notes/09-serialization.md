# 09. Data serialization

Book chapter: https://build-your-own.org/redis/09_serialization.html

## What I built

- [src/serialize.cpp](../../src/serialize.cpp): writers for each reply type
  and a decoder for untrusted input
- Every command now returns a typed value, and there is a `KEYS` command
- [src/format.cpp](../../src/format.cpp): redis-cli style output for the client

```
$ ./build/client set name lucky
(nil)
$ ./build/client get name
"lucky"
$ ./build/client del name
(integer) 1
$ ./build/client keys
1) "greeting"
2) "raw"
$ ./build/client nope
(error) unknown command 'nope'
```

## Format

Tag, length, value. One byte of tag says what follows.

| Tag | Type | Layout after the tag |
|---|---|---|
| 0 | nil | nothing |
| 1 | error | code (4B), length (4B), message |
| 2 | string | length (4B), bytes |
| 3 | integer | int64 (8B) |
| 4 | double | IEEE 754 bits (8B) |
| 5 | array | count (4B), then that many values |

All integers are little-endian. A response frame holds exactly one value.

## What I learned

Typed replies remove ambiguity. With a status and a byte string, an empty value
and "OK, nothing to say" looked the same in the client. Now `GET` of an empty
value is `""` and a missing key is `(nil)`. `DEL` can return a count the way
Redis does.

TLV formats are easy to extend. Adding a type is a new tag and a new case in
the decoder. Arrays hold any values, including arrays, so nested replies (the
sorted set range queries later) need no new format work.

Arrays need their count before their items. `KEYS` writes the count from
`hm_size` up front, then the keys. For replies where the count is not known in
advance, the same trick as the frame length applies: reserve the field and
patch it afterwards.

A decoder for network input has to assume the worst. The server never decodes
replies, but the client does, and a client should not trust a server either.
`parse_value` bounds-checks every read, rejects an array count larger than the
bytes left before allocating anything (otherwise a 5-byte message could ask
for 4 billion items), and caps nesting at 64 levels so a reply like
`[[[[...]]]]` cannot overflow the stack of a recursive decoder. 50k random
inputs run under ASan to back that up.

Doubles travel as raw bits. Copying the 8 bytes of an IEEE 754 value keeps NaN,
infinity and -0.0 exactly. Printing and parsing decimal text would not.

Replies can outgrow the frame limit. `KEYS` over enough large keys builds a
reply over 32 MiB, which the client would refuse. `end_response` checks the
final size and, if it is over, truncates the buffer back to the frame start and
writes an `ERR_TOO_BIG` error instead. That needed a `truncate` on `Buffer`.

Presentation is code too. Matching redis-cli output (quoting, escaping
unprintable bytes, aligning nested array labels) is fiddly enough to deserve
its own module and tests, separate from the networking in the client.

## Tests

- [tests/test_serialize.cpp](../../tests/test_serialize.cpp): exact bytes per
  type, int64 and double edge values, nested arrays, every truncated prefix,
  unknown tags, a 4-billion-item array header, the depth limit, random input.
- [tests/test_commands.cpp](../../tests/test_commands.cpp): typed results for
  every command, `KEYS` mid-resize, `KEYS` hitting the size limit.
- [tests/test_format.cpp](../../tests/test_format.cpp): escaping and nested
  array layout.
- [tests/test_protocol.cpp](../../tests/test_protocol.cpp): an oversized reply
  is rolled back without touching replies queued before it.
- [tests/integration.sh](../../tests/integration.sh): real client output for
  every command.

## Known gaps

- `SET` returns nil because the format has no "simple status" type. Redis
  replies `+OK`.
- `KEYS` takes no pattern and walks the whole keyspace in one call. Redis
  offers `SCAN` for incremental iteration.
- There is no map type yet. Redis 7 (RESP3) has one.
