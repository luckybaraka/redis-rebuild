#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "commands.h"
#include "protocol.h"
#include "serialize.h"
#include "thread_pool.h"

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

// Sorted sets.

static void test_zadd_and_zscore() {
    Database db;
    Value v = run(db, {"zadd", "board", "1.5", "alice"});
    CHECK_EQ(v.tag, TAG_INT);
    CHECK_EQ(v.num, 1);
    CHECK_EQ(run(db, {"zadd", "board", "2", "alice"}).num, 0);  // update, not add

    v = run(db, {"zscore", "board", "alice"});
    CHECK_EQ(v.tag, TAG_DBL);
    CHECK(v.dbl == 2);
    CHECK_EQ(run(db, {"zscore", "board", "bob"}).tag, TAG_NIL);
    CHECK_EQ(run(db, {"zscore", "missing", "bob"}).tag, TAG_NIL);
}

static void test_zadd_rejects_bad_scores() {
    Database db;
    for (const char *bad : {"", "abc", "1.5x", "nan", " "}) {
        Value v = run(db, {"zadd", "z", bad, "m"});
        CHECK_EQ(v.tag, TAG_ERR);
        CHECK_EQ(v.code, (uint32_t)ERR_BAD_ARG);
    }
    CHECK_EQ(hm_size(&db.keys), 0u);  // nothing created on error
    CHECK_EQ(run(db, {"zadd", "z", "-1e3", "m"}).num, 1);
    CHECK_EQ(run(db, {"zadd", "z", "inf", "n"}).num, 1);
}

static void test_zrem() {
    Database db;
    run(db, {"zadd", "z", "1", "a"});
    run(db, {"zadd", "z", "2", "b"});
    CHECK_EQ(run(db, {"zrem", "z", "a"}).num, 1);
    CHECK_EQ(run(db, {"zrem", "z", "a"}).num, 0);
    CHECK_EQ(run(db, {"zrem", "missing", "a"}).num, 0);
    CHECK_EQ(run(db, {"zscore", "z", "b"}).dbl, 2);
}

// Removing the last member deletes the key, as in Redis.
static void test_empty_zset_is_deleted() {
    Database db;
    run(db, {"zadd", "z", "1", "a"});
    run(db, {"zrem", "z", "a"});
    CHECK_EQ(hm_size(&db.keys), 0u);
    CHECK(run(db, {"keys"}).items.empty());
}

// Wrong-type access is an error, except SET, which replaces anything.
static void test_type_errors() {
    Database db;
    run(db, {"set", "s", "text"});
    run(db, {"zadd", "z", "1", "a"});

    Value v = run(db, {"zadd", "s", "1", "a"});
    CHECK_EQ(v.tag, TAG_ERR);
    CHECK_EQ(v.code, (uint32_t)ERR_BAD_TYP);
    CHECK_EQ(run(db, {"zscore", "s", "a"}).code, (uint32_t)ERR_BAD_TYP);
    CHECK_EQ(run(db, {"zrem", "s", "a"}).code, (uint32_t)ERR_BAD_TYP);
    CHECK_EQ(run(db, {"zquery", "s", "0", "", "0", "10"}).code, (uint32_t)ERR_BAD_TYP);
    CHECK_EQ(run(db, {"get", "z"}).code, (uint32_t)ERR_BAD_TYP);
    CHECK(run(db, {"get", "s"}).str == "text");  // untouched by the failed zadd

    run(db, {"set", "z", "now a string"});
    CHECK(run(db, {"get", "z"}).str == "now a string");
    CHECK_EQ(run(db, {"del", "s"}).num, 1);
}

// Pull name/score pairs out of a ZQUERY reply.
static std::vector<std::pair<std::string, double>> pairs(const Value &v) {
    std::vector<std::pair<std::string, double>> out;
    CHECK_EQ(v.tag, TAG_ARR);
    CHECK_EQ(v.items.size() % 2, 0u);
    for (size_t i = 0; i + 1 < v.items.size(); i += 2) {
        out.push_back({v.items[i].str, v.items[i + 1].dbl});
    }
    return out;
}

static void test_zquery() {
    Database db;
    run(db, {"zadd", "z", "1", "a"});
    run(db, {"zadd", "z", "2", "b"});
    run(db, {"zadd", "z", "2", "c"});
    run(db, {"zadd", "z", "3", "d"});
    typedef std::vector<std::pair<std::string, double>> Pairs;

    CHECK(pairs(run(db, {"zquery", "z", "0", "", "0", "10"})) ==
          (Pairs{{"a", 1}, {"b", 2}, {"c", 2}, {"d", 3}}));
    CHECK(pairs(run(db, {"zquery", "z", "2", "", "0", "2"})) == (Pairs{{"b", 2}, {"c", 2}}));
    CHECK(pairs(run(db, {"zquery", "z", "2", "b", "1", "10"})) == (Pairs{{"c", 2}, {"d", 3}}));
    CHECK(pairs(run(db, {"zquery", "z", "2", "", "-1", "1"})) == (Pairs{{"a", 1}}));
    CHECK(pairs(run(db, {"zquery", "z", "9", "", "0", "10"})).empty());
    CHECK(pairs(run(db, {"zquery", "z", "0", "", "0", "0"})).empty());
    CHECK(pairs(run(db, {"zquery", "z", "0", "", "99", "10"})).empty());
    CHECK(pairs(run(db, {"zquery", "missing", "0", "", "0", "10"})).empty());

    CHECK_EQ(run(db, {"zquery", "z", "x", "", "0", "10"}).code, (uint32_t)ERR_BAD_ARG);
    CHECK_EQ(run(db, {"zquery", "z", "0", "", "0", "ten"}).code, (uint32_t)ERR_BAD_ARG);
}

static void test_zrank() {
    Database db;
    run(db, {"zadd", "z", "30", "c"});
    run(db, {"zadd", "z", "10", "a"});
    run(db, {"zadd", "z", "20", "b"});
    CHECK_EQ(run(db, {"zrank", "z", "a"}).num, 0);
    CHECK_EQ(run(db, {"zrank", "z", "b"}).num, 1);
    CHECK_EQ(run(db, {"zrank", "z", "c"}).num, 2);
    run(db, {"zadd", "z", "5", "c"});  // moves to the front
    CHECK_EQ(run(db, {"zrank", "z", "c"}).num, 0);
    CHECK_EQ(run(db, {"zrank", "z", "a"}).num, 1);
    CHECK_EQ(run(db, {"zrank", "z", "nope"}).tag, TAG_NIL);
    CHECK_EQ(run(db, {"zrank", "missing", "a"}).tag, TAG_NIL);
}

// TTLs, driven by a fake clock so the tests never sleep.

static uint64_t g_now = 1000000;
static uint64_t fake_clock() {
    return g_now;
}

static void test_pexpire_and_pttl() {
    Database db;
    db.clock = fake_clock;
    run(db, {"set", "k", "v"});
    CHECK_EQ(run(db, {"pttl", "k"}).num, -1);        // no TTL
    CHECK_EQ(run(db, {"pttl", "missing"}).num, -2);  // no key
    CHECK_EQ(run(db, {"pexpire", "missing", "100"}).num, 0);

    CHECK_EQ(run(db, {"pexpire", "k", "500"}).num, 1);
    CHECK_EQ(run(db, {"pttl", "k"}).num, 500);
    g_now += 200;
    CHECK_EQ(run(db, {"pttl", "k"}).num, 300);
    CHECK(run(db, {"get", "k"}).str == "v");
}

// Once the TTL passes the key is gone for every command, even before the
// event loop gets around to deleting it.
static void test_expired_key_is_invisible() {
    Database db;
    db.clock = fake_clock;
    run(db, {"set", "k", "v"});
    run(db, {"set", "other", "x"});
    run(db, {"pexpire", "k", "100"});
    g_now += 100;
    CHECK(key_set(db) == (std::set<std::string>{"other"}));
    CHECK_EQ(run(db, {"get", "k"}).tag, TAG_NIL);
    CHECK_EQ(run(db, {"pttl", "k"}).num, -2);
    CHECK_EQ(run(db, {"del", "k"}).num, 0);
    CHECK_EQ(hm_size(&db.keys), 1u);
    CHECK(db.ttl_heap.empty());
}

static void test_pexpire_zero_or_negative_deletes() {
    Database db;
    db.clock = fake_clock;
    run(db, {"set", "a", "1"});
    run(db, {"set", "b", "1"});
    CHECK_EQ(run(db, {"pexpire", "a", "0"}).num, 1);
    CHECK_EQ(run(db, {"pexpire", "b", "-5"}).num, 1);
    CHECK_EQ(hm_size(&db.keys), 0u);
    CHECK_EQ(run(db, {"pexpire", "a", "abc"}).code, (uint32_t)ERR_BAD_ARG);
}

static void test_persist_and_set_clear_ttl() {
    Database db;
    db.clock = fake_clock;
    run(db, {"set", "k", "v"});
    run(db, {"pexpire", "k", "100"});
    CHECK_EQ(run(db, {"persist", "k"}).num, 1);
    CHECK_EQ(run(db, {"persist", "k"}).num, 0);
    CHECK_EQ(run(db, {"pttl", "k"}).num, -1);

    run(db, {"pexpire", "k", "100"});
    run(db, {"set", "k", "new"});  // SET drops the TTL, as in Redis
    CHECK_EQ(run(db, {"pttl", "k"}).num, -1);
    g_now += 1000;
    CHECK(run(db, {"get", "k"}).str == "new");
    CHECK(db.ttl_heap.empty());
}

// Setting a new TTL replaces the old one rather than adding a second.
static void test_pexpire_replaces_ttl() {
    Database db;
    db.clock = fake_clock;
    run(db, {"set", "k", "v"});
    run(db, {"pexpire", "k", "100"});
    run(db, {"pexpire", "k", "5000"});
    CHECK_EQ(db.ttl_heap.size(), 1u);
    g_now += 200;
    CHECK(run(db, {"get", "k"}).str == "v");
}

static void test_sorted_sets_expire_too() {
    Database db;
    db.clock = fake_clock;
    run(db, {"zadd", "z", "1", "a"});
    run(db, {"pexpire", "z", "50"});
    g_now += 50;
    CHECK_EQ(run(db, {"zscore", "z", "a"}).tag, TAG_NIL);
    CHECK_EQ(hm_size(&db.keys), 0u);
}

// Active expiry: the event loop's job, bounded per call.
static void test_expire_keys_in_batches() {
    Database db;
    db.clock = fake_clock;
    for (int i = 0; i < 10; i++) {
        std::string key = "k" + std::to_string(i);
        run(db, {"set", key, "v"});
        run(db, {"pexpire", key, std::to_string(100 + i * 10)});  // due 100..190
    }
    run(db, {"set", "keep", "v"});

    CHECK_EQ(db_expiry_wait_ms(db, g_now), 100);
    CHECK_EQ(db_expire_keys(db, g_now, 100), 0u);  // nothing due yet

    uint64_t later = g_now + 150;                    // k0..k5 are due
    CHECK_EQ(db_expiry_wait_ms(db, later), 0);
    CHECK_EQ(db_expire_keys(db, later, 4), 4u);      // capped at 4
    CHECK_EQ(db_expire_keys(db, later, 100), 2u);    // the rest of the due ones
    CHECK_EQ(hm_size(&db.keys), 5u);                 // k6..k9 and keep
    CHECK_EQ(db_expiry_wait_ms(db, later), 10);      // k6 is due at +160

    CHECK_EQ(db_expire_keys(db, later + 1000, 100), 4u);
    CHECK_EQ(db_expiry_wait_ms(db, later + 1000), -1);
    CHECK(run(db, {"get", "keep"}).str == "v");
}

static void test_dbsize() {
    Database db;
    db.clock = fake_clock;
    CHECK_EQ(run(db, {"dbsize"}).num, 0);
    run(db, {"set", "a", "1"});
    run(db, {"zadd", "z", "1", "m"});
    CHECK_EQ(run(db, {"dbsize"}).num, 2);

    // An expired key still counts until something deletes it.
    run(db, {"pexpire", "a", "10"});
    g_now += 10;
    CHECK_EQ(run(db, {"dbsize"}).num, 2);
    db_expire_keys(db, g_now, 100);
    CHECK_EQ(run(db, {"dbsize"}).num, 1);
}

// Large sorted sets are freed on the thread pool. ASan's leak check at
// exit proves the workers really freed them; the replies prove the key is
// gone right away.

static void fill_zset(Database &db, const std::string &key, int n) {
    for (int i = 0; i < n; i++) {
        run(db, {"zadd", key, std::to_string(i), "m" + std::to_string(i)});
    }
}

static void test_del_large_zset_on_pool() {
    ThreadPool pool;
    thread_pool_start(&pool, 2);
    {
        Database db;
        db.pool = &pool;
        fill_zset(db, "big", 5000);
        fill_zset(db, "small", 10);
        CHECK_EQ(run(db, {"del", "big"}).num, 1);
        CHECK_EQ(run(db, {"del", "small"}).num, 1);
        CHECK_EQ(run(db, {"zscore", "big", "m1"}).tag, TAG_NIL);
        CHECK_EQ(run(db, {"dbsize"}).num, 0);
    }
    thread_pool_stop(&pool);
}

static void test_set_over_large_zset_on_pool() {
    ThreadPool pool;
    thread_pool_start(&pool, 2);
    {
        Database db;
        db.pool = &pool;
        fill_zset(db, "k", 3000);
        run(db, {"set", "k", "plain"});
        CHECK(run(db, {"get", "k"}).str == "plain");
    }
    thread_pool_stop(&pool);
}

static void test_large_zset_expiry_on_pool() {
    ThreadPool pool;
    thread_pool_start(&pool, 2);
    {
        Database db;
        db.pool = &pool;
        db.clock = fake_clock;
        fill_zset(db, "k", 3000);
        run(db, {"pexpire", "k", "10"});
        g_now += 10;
        CHECK_EQ(db_expire_keys(db, g_now, 100), 1u);
        CHECK_EQ(run(db, {"dbsize"}).num, 0);
    }
    thread_pool_stop(&pool);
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
    RUN(test_zadd_and_zscore);
    RUN(test_zadd_rejects_bad_scores);
    RUN(test_zrem);
    RUN(test_empty_zset_is_deleted);
    RUN(test_type_errors);
    RUN(test_zquery);
    RUN(test_zrank);
    RUN(test_pexpire_and_pttl);
    RUN(test_expired_key_is_invisible);
    RUN(test_pexpire_zero_or_negative_deletes);
    RUN(test_persist_and_set_clear_ttl);
    RUN(test_pexpire_replaces_ttl);
    RUN(test_sorted_sets_expire_too);
    RUN(test_expire_keys_in_batches);
    RUN(test_dbsize);
    RUN(test_del_large_zset_on_pool);
    RUN(test_set_over_large_zset_on_pool);
    RUN(test_large_zset_expiry_on_pool);
    return check_summary();
}
