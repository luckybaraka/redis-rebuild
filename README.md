# redis-rebuild

A Redis-style key-value server written from scratch in C++, following the
chapters of [Build Your Own Redis with C/C++](https://build-your-own.org/redis/).

Each chapter lands as a series of small commits with tests. Notes on what each
step taught me live in [docs/notes](docs/notes).

## Requirements

- Linux (the server uses POSIX sockets)
- g++ with C++17 support
- make

## Build

```sh
make
```

Binaries go to `build/`.
