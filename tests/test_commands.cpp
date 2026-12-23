#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "commands.h"
#include "protocol.h"
#include "serialize.h"

// Run cmd and decode the single reply frame it produced.
static Value run(Database &db, std::vector<std::string> cmd) {
    Buffer out;
    run_command(db, cmd, out);

    Value v;
    v.tag = 0xff;
    if (out.size() < kHeaderSize) {
        CHECK(out.size() >= kHeaderSize);
        return v;
    }
    uint32_t len = get_u32_le(out.data());
    CHECK_EQ(len + kHeaderSize, out.size());  // exactly one frame
    CHECK_EQ(parse_value(out.data() + kHeaderSize, len, v), 0);
    return v;
}

static void test_get_missing_key() {
    Database db;
    CHECK_EQ(run(db, {"get", "nope"}).tag, TAG_NIL);
}

static void test_set_then_get() {
    Database db;
    CHECK_EQ(run(db, {"set", "name", "lucky"}).tag, TAG_NIL);
    Value v = run(db, {"get", "name"});
    CHECK_EQ(v.tag, TAG_STR);
    CHECK(v.str == "lucky");
}

static void test_set_overwrites() {
    Database db;
    run(db, {"set", "k", "first"});
    run(db, {"set", "k", "second"});
    CHECK(run(db, {"get", "k"}).str == "second");
    CHECK_EQ(hm_size(&db.keys), 1u);
}

// DEL answers with how many keys it removed, like Redis.
static void test_del_returns_count() {
    Database db;
    run(db, {"set", "k", "v"});
    Value v = run(db, {"del", "k"});
    CHECK_EQ(v.tag, TAG_INT);
    CHECK_EQ(v.num, 1);
    CHECK_EQ(run(db, {"get", "k"}).tag, TAG_NIL);
    CHECK_EQ(run(db, {"del", "k"}).num, 0);
}

static void test_binary_keys_and_values() {
    Database db;
    std::string key("k\0ey", 4);
    std::string value("\0\xff\n", 3);
    run(db, {"set", key, value});
    CHECK(run(db, {"get", key}).str == value);
    CHECK_EQ(run(db, {"get", "k"}).tag, TAG_NIL);
}

// An empty value is a string, which the typed reply can now tell apart
// from a missing key.
static void test_empty_value_is_not_nil() {
    Database db;
    run(db, {"set", "k", ""});
    Value v = run(db, {"get", "k"});
    CHECK_EQ(v.tag, TAG_STR);
    CHECK(v.str.empty());
}

static void test_command_names_ignore_case() {
    Database db;
    run(db, {"SET", "k", "v"});
    CHECK(run(db, {"Get", "k"}).str == "v");
}

static void test_unknown_command() {
    Database db;
    Value v = run(db, {"flushall"});
    CHECK_EQ(v.tag, TAG_ERR);
    CHECK_EQ(v.code, (uint32_t)ERR_UNKNOWN);
    CHECK(v.str == "unknown command 'flushall'");
}

static void test_wrong_arg_count() {
    Database db;
    Value v = run(db, {"set", "k"});
    CHECK_EQ(v.tag, TAG_ERR);
    CHECK_EQ(v.code, (uint32_t)ERR_BAD_ARG);
    CHECK(v.str == "wrong number of arguments for 'set'");
    CHECK_EQ(run(db, {"get"}).tag, TAG_ERR);
    CHECK_EQ(run(db, {"get", "a", "b"}).tag, TAG_ERR);
    CHECK_EQ(hm_size(&db.keys), 0u);
}

static void test_empty_command() {
    Database db;
    CHECK_EQ(run(db, {}).tag, TAG_ERR);
}

static void test_keys_on_empty_db() {
    Database db;
    Value v = run(db, {"keys"});
    CHECK_EQ(v.tag, TAG_ARR);
    CHECK(v.items.empty());
}

static std::set<std::string> key_set(Database &db) {
    std::set<std::string> keys;
    for (const Value &item : run(db, {"keys"}).items) {
        CHECK_EQ(item.tag, TAG_STR);
        keys.insert(item.str);
    }
    return keys;
}

static void test_keys_lists_every_key() {
    Database db;
    run(db, {"set", "a", "1"});
    run(db, {"set", "b", "2"});
    run(db, {"set", "c", "3"});
    run(db, {"del", "b"});
    CHECK(key_set(db) == (std::set<std::string>{"a", "c"}));
}

// Keys must all show up even while the table is halfway through a resize
// and split across two arrays.
static void test_keys_during_resize() {
    Database db;
    std::set<std::string> want;
    while (!(db.keys.older.tab && db.keys.older.size > kRehashingWork)) {
        std::string k = "k" + std::to_string(want.size());
        run(db, {"set", k, "v"});
        want.insert(k);
    }
    CHECK(key_set(db) == want);
}

// KEYS over 33 one-MiB keys would be a 33 MiB reply, past the limit.
static void test_keys_reply_too_big() {
    Database db;
    for (int i = 0; i < 33; i++) {
        run(db, {"set", std::string(1 << 20, (char)('a' + i % 26)) + std::to_string(i), "v"});
    }
    Value v = run(db, {"keys"});
    CHECK_EQ(v.tag, TAG_ERR);
    CHECK_EQ(v.code, (uint32_t)ERR_TOO_BIG);
}

// Enough keys to go through many resizes, then delete half. ASan checks
// nothing leaks and the destructor frees what is left.
static void test_many_keys() {
    Database db;
    const int n = 50000;
    for (int i = 0; i < n; i++) {
        run(db, {"set", "key:" + std::to_string(i), std::to_string(i * 2)});
    }
    CHECK_EQ(hm_size(&db.keys), (size_t)n);
    bool all_found = true;
    for (int i = 0; i < n; i++) {
        if (run(db, {"get", "key:" + std::to_string(i)}).str != std::to_string(i * 2)) {
            all_found = false;
        }
    }
    CHECK(all_found);
    for (int i = 0; i < n; i += 2) {
        run(db, {"del", "key:" + std::to_string(i)});
    }
    CHECK_EQ(hm_size(&db.keys), (size_t)n / 2);
    CHECK_EQ(run(db, {"get", "key:0"}).tag, TAG_NIL);
    CHECK(run(db, {"get", "key:1"}).str == "2");
}

int main() {
    RUN(test_get_missing_key);
    RUN(test_set_then_get);
    RUN(test_set_overwrites);
    RUN(test_del_returns_count);
    RUN(test_binary_keys_and_values);
    RUN(test_empty_value_is_not_nil);
    RUN(test_command_names_ignore_case);
    RUN(test_unknown_command);
    RUN(test_wrong_arg_count);
    RUN(test_empty_command);
    RUN(test_keys_on_empty_db);
    RUN(test_keys_lists_every_key);
    RUN(test_keys_during_resize);
    RUN(test_keys_reply_too_big);
    RUN(test_many_keys);
    return check_summary();
}
