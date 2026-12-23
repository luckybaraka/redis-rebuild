#include <string>
#include <vector>

#include "check.h"
#include "commands.h"
#include "protocol.h"

struct Reply {
    uint32_t status = 0xffffffff;
    std::string data;
};

// Run cmd and decode the single frame it produced.
static Reply run(Database &db, std::vector<std::string> cmd) {
    Buffer out;
    run_command(db, cmd, out);

    Reply r;
    CHECK(out.size() >= kHeaderSize + 4);
    uint32_t len = get_u32_le(out.data());
    CHECK_EQ(len + kHeaderSize, out.size());  // exactly one frame
    std::string body((const char *)out.data() + kHeaderSize, len);
    CHECK_EQ(parse_response(body, r.status, r.data), 0);
    return r;
}

static void test_get_missing_key() {
    Database db;
    Reply r = run(db, {"get", "nope"});
    CHECK_EQ(r.status, (uint32_t)RES_NX);
    CHECK(r.data.empty());
}

static void test_set_then_get() {
    Database db;
    CHECK_EQ(run(db, {"set", "name", "lucky"}).status, (uint32_t)RES_OK);
    Reply r = run(db, {"get", "name"});
    CHECK_EQ(r.status, (uint32_t)RES_OK);
    CHECK(r.data == "lucky");
}

static void test_set_overwrites() {
    Database db;
    run(db, {"set", "k", "first"});
    run(db, {"set", "k", "second"});
    CHECK(run(db, {"get", "k"}).data == "second");
    CHECK_EQ(db.data.size(), 1u);
}

static void test_del() {
    Database db;
    run(db, {"set", "k", "v"});
    CHECK_EQ(run(db, {"del", "k"}).status, (uint32_t)RES_OK);
    CHECK_EQ(run(db, {"get", "k"}).status, (uint32_t)RES_NX);
    // Deleting a missing key is not an error.
    CHECK_EQ(run(db, {"del", "k"}).status, (uint32_t)RES_OK);
}

static void test_binary_keys_and_values() {
    Database db;
    std::string key("k\0ey", 4);
    std::string value("\0\xff\n", 3);
    run(db, {"set", key, value});
    CHECK(run(db, {"get", key}).data == value);
    CHECK_EQ(run(db, {"get", "k"}).status, (uint32_t)RES_NX);
}

static void test_empty_value() {
    Database db;
    run(db, {"set", "k", ""});
    Reply r = run(db, {"get", "k"});
    CHECK_EQ(r.status, (uint32_t)RES_OK);  // present but empty, not NX
    CHECK(r.data.empty());
}

static void test_command_names_ignore_case() {
    Database db;
    run(db, {"SET", "k", "v"});
    CHECK(run(db, {"Get", "k"}).data == "v");
}

static void test_unknown_command() {
    Database db;
    Reply r = run(db, {"flushall"});
    CHECK_EQ(r.status, (uint32_t)RES_ERR);
    CHECK(r.data == "unknown command 'flushall'");
}

static void test_wrong_arg_count() {
    Database db;
    Reply r = run(db, {"set", "k"});
    CHECK_EQ(r.status, (uint32_t)RES_ERR);
    CHECK(r.data == "wrong number of arguments for 'set'");
    CHECK_EQ(run(db, {"get"}).status, (uint32_t)RES_ERR);
    CHECK_EQ(run(db, {"get", "a", "b"}).status, (uint32_t)RES_ERR);
    CHECK(db.data.empty());
}

static void test_empty_command() {
    Database db;
    CHECK_EQ(run(db, {}).status, (uint32_t)RES_ERR);
}

int main() {
    RUN(test_get_missing_key);
    RUN(test_set_then_get);
    RUN(test_set_overwrites);
    RUN(test_del);
    RUN(test_binary_keys_and_values);
    RUN(test_empty_value);
    RUN(test_command_names_ignore_case);
    RUN(test_unknown_command);
    RUN(test_wrong_arg_count);
    RUN(test_empty_command);
    return check_summary();
}
