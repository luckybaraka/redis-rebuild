#!/usr/bin/env bash
# Starts the real server and talks to it with the real client.
set -euo pipefail

BIN=${BIN:-build}
PORT=${PORT:-$((20000 + RANDOM % 20000))}
LOG=$(mktemp)
failures=0

"$BIN/server" "$PORT" 2>"$LOG" &
server_pid=$!
trap 'kill $server_pid 2>/dev/null || true; rm -f "$LOG"' EXIT

# Wait for the port to open instead of sleeping a fixed time.
for _ in $(seq 50); do
    if (exec 3<>"/dev/tcp/127.0.0.1/$PORT") 2>/dev/null; then break; fi
    sleep 0.1
done

expect() {
    local name=$1 want=$2 got=$3
    if [[ "$got" == "$want" ]]; then
        echo "ok   $name"
    else
        echo "FAIL $name"
        echo "  want: $(printf %q "$want")"
        echo "  got:  $(printf %q "$got")"
        failures=$((failures + 1))
    fi
}

expect "single request" "server says: hello" \
    "$("$BIN/client" "$PORT" hello)"

expect "pipelined requests on one connection" \
    $'server says: a\nserver says: b\nserver says: c' \
    "$("$BIN/client" "$PORT" a b c)"

# A header that claims 1 MiB must be refused without taking the server down.
exec 3<>"/dev/tcp/127.0.0.1/$PORT"
printf '\x00\x00\x10\x00' >&3
exec 3>&-
expect "server survives an oversized header" "server says: still-there" \
    "$("$BIN/client" "$PORT" still-there)"

# A client that sends half a header and hangs up.
exec 3<>"/dev/tcp/127.0.0.1/$PORT"
printf '\x05\x00' >&3
exec 3>&-
expect "server survives a truncated header" "server says: again" \
    "$("$BIN/client" "$PORT" again)"

# An idle client holding a connection open must not block anyone else.
# With the old blocking loop this hung until the idle client left.
exec 4<>"/dev/tcp/127.0.0.1/$PORT"
expect "idle client does not block others" "server says: hi" \
    "$(timeout 2 "$BIN/client" "$PORT" hi)"
exec 4>&-

expect "client rejects an oversized message" "1" \
    "$("$BIN/client" "$PORT" "$(head -c 4097 /dev/zero | tr '\0' x)" >/dev/null 2>&1; echo $?)"

echo "integration: $failures failed"
exit $((failures > 0))
