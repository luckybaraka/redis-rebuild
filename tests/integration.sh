#!/usr/bin/env bash
# Starts the real server and talks to it with the real client.
set -euo pipefail

BIN=${BIN:-build}
LOG=$(mktemp)
failures=0

# Port 0 lets the kernel pick a free port, so there is nothing to collide
# with. The server prints the one it got.
"$BIN/server" 0 2>"$LOG" &
server_pid=$!
trap 'kill $server_pid 2>/dev/null || true; rm -f "$LOG"' EXIT

PORT=
for _ in $(seq 50); do
    PORT=$(sed -n 's/^listening on port \([0-9]*\)$/\1/p' "$LOG")
    if [[ -n "$PORT" ]] || ! kill -0 "$server_pid" 2>/dev/null; then break; fi
    sleep 0.1
done
if [[ -z "$PORT" ]]; then
    echo "server did not start:"
    cat "$LOG"
    exit 1
fi

cli() {
    "$BIN/client" -p "$PORT" "$@" 2>&1 || true
}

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

expect "get on a missing key" "(nil)" "$(cli get name)"
expect "set" "(nil)" "$(cli set name lucky)"
expect "get after set" '"lucky"' "$(cli get name)"
expect "value with spaces" "(nil)" "$(cli set greeting 'hello there')"
expect "get value with spaces" '"hello there"' "$(cli get greeting)"
expect "unprintable bytes are escaped" '"tab\there\x01"' \
    "$(cli set raw $'tab\there\x01' >/dev/null; cli get raw)"
expect "empty value is a string, not nil" '""' "$(cli set blank '' >/dev/null; cli get blank)"
expect "del returns the count" "(integer) 1" "$(cli del name)"
expect "del of a missing key" "(integer) 0" "$(cli del name)"
expect "get after del" "(nil)" "$(cli get name)"
# KEYS order is up to the hash table, so compare the sorted names. Runs
# before the sorted set checks below add more keys.
expect "keys" $'"blank"\n"greeting"\n"raw"' "$(cli keys | sed 's/^[0-9]*) //' | sort)"
expect "keys after del" $'1) "greeting"' "$(cli del raw >/dev/null; cli del blank >/dev/null; cli keys)"
expect "zadd new member" "(integer) 1" "$(cli zadd board 10 alice)"
expect "zadd update" "(integer) 0" "$(cli zadd board 15 alice >/dev/null; cli zadd board 10 alice)"
expect "zscore" "(double) 10" "$(cli zadd board 20 bob >/dev/null; cli zscore board alice)"
expect "zquery" $'1) "alice"\n2) (double) 10\n3) "bob"\n4) (double) 20' \
    "$(cli zquery board 0 '' 0 10)"
expect "zquery with offset and limit" $'1) "bob"\n2) (double) 20' "$(cli zquery board 0 '' 1 1)"
expect "zrank" "(integer) 1" "$(cli zrank board bob)"
expect "zrem" "(integer) 1" "$(cli zrem board alice)"
expect "get on a sorted set" "(error) key holds the wrong kind of value" "$(cli get board)"
expect "bad score" "(error) score is not a valid number" "$(cli zadd board ten carol)"
expect "pttl without ttl" "(integer) -1" "$(cli set session abc >/dev/null; cli pttl session)"
expect "pexpire" "(integer) 1" "$(cli pexpire session 60000)"
expect "pttl counts down" "yes" \
    "$(t=$(cli pttl session | awk '{print $2}'); [[ $t -gt 59000 && $t -le 60000 ]] && echo yes)"
expect "persist" "(integer) 1" "$(cli persist session)"
expect "pttl on missing key" "(integer) -2" "$(cli pttl nothing)"
expect "key expires" "(nil)" "$(cli pexpire session 50 >/dev/null; sleep 0.2; cli get session)"
expect "unknown command" "(error) unknown command 'ping'" "$(cli ping)"
expect "wrong arity" "(error) wrong number of arguments for 'get'" "$(cli get a b)"
expect "client exits non-zero on error" "1" \
    "$("$BIN/client" -p "$PORT" nope >/dev/null 2>&1; echo $?)"

# A header claiming about 2 GiB must be refused without taking the server down.
exec 3<>"/dev/tcp/127.0.0.1/$PORT"
printf '\xff\xff\xff\x7f' >&3
exec 3>&-
expect "server survives an oversized header" "(nil)" "$(cli get name)"

# A client that sends half a header and hangs up.
exec 3<>"/dev/tcp/127.0.0.1/$PORT"
printf '\x05\x00' >&3
exec 3>&-
expect "server survives a truncated header" "(nil)" "$(cli get name)"

# A complete frame whose body is not a command list.
exec 3<>"/dev/tcp/127.0.0.1/$PORT"
printf '\x04\x00\x00\x00junk' >&3
exec 3>&-
expect "server survives a malformed body" '"hello there"' "$(cli get greeting)"

# An idle client holding a connection open must not block anyone else.
exec 4<>"/dev/tcp/127.0.0.1/$PORT"
expect "idle client does not block others" '"hello there"' \
    "$(timeout 2 "$BIN/client" -p "$PORT" get greeting)"
exec 4>&-

echo "integration: $failures failed"
exit $((failures > 0))
