#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "check.h"
#include "format.h"

static Value str(const std::string &s) {
    Value v;
    v.tag = TAG_STR;
    v.str = s;
    return v;
}

static Value num(int64_t n) {
    Value v;
    v.tag = TAG_INT;
    v.num = n;
    return v;
}

static Value arr(std::vector<Value> items) {
    Value v;
    v.tag = TAG_ARR;
    v.items = std::move(items);
    return v;
}

static void test_scalars() {
    CHECK(format_value(Value()) == "(nil)\n");
    CHECK(format_value(num(-42)) == "(integer) -42\n");
    CHECK(format_value(str("lucky")) == "\"lucky\"\n");

    Value d;
    d.tag = TAG_DBL;
    d.dbl = 1.5;
    CHECK(format_value(d) == "(double) 1.5\n");

    Value e;
    e.tag = TAG_ERR;
    e.str = "unknown command 'x'";
    CHECK(format_value(e) == "(error) unknown command 'x'\n");
}

static std::string dbl(double d) {
    Value v;
    v.tag = TAG_DBL;
    v.dbl = d;
    return format_value(v);
}

// Shortest text that still reads back as the same double.
static void test_doubles_print_shortest_exact_form() {
    CHECK(dbl(1.1) == "(double) 1.1\n");
    CHECK(dbl(0.1 + 0.2) == "(double) 0.30000000000000004\n");  // really not 0.3
    CHECK(dbl(1.0 / 3) == "(double) 0.3333333333333333\n");
    CHECK(dbl(100) == "(double) 100\n");  // not 1e+02
    CHECK(dbl(123456789) == "(double) 123456789\n");
    CHECK(dbl(0.000125) == "(double) 0.000125\n");
    CHECK(dbl(-2.5) == "(double) -2.5\n");
    CHECK(dbl(1e300) == "(double) 1e+300\n");
    CHECK(dbl(-0.0) == "(double) -0\n");
    CHECK(dbl(1.0 / 0.0) == "(double) inf\n");
}

// Whatever is printed must parse back to the identical double.
static void test_doubles_round_trip() {
    srand(14);
    bool ok = true;
    for (int i = 0; i < 100000 && ok; i++) {
        uint64_t bits = ((uint64_t)rand() << 33) ^ ((uint64_t)rand() << 11) ^ (uint64_t)rand();
        double d;
        memcpy(&d, &bits, 8);
        if (isnan(d)) {
            continue;
        }
        std::string text = dbl(d).substr(9);  // drop "(double) "
        ok = strtod(text.c_str(), nullptr) == d;
    }
    CHECK(ok);
}

static void test_string_escaping() {
    CHECK(format_value(str("")) == "\"\"\n");
    CHECK(format_value(str("say \"hi\"\\")) == "\"say \\\"hi\\\"\\\\\"\n");
    CHECK(format_value(str(std::string("a\0\n\t\xff", 5))) == "\"a\\x00\\n\\t\\xff\"\n");
}

static void test_arrays() {
    CHECK(format_value(arr({})) == "(empty array)\n");
    CHECK(format_value(arr({str("a"), num(2)})) == "1) \"a\"\n2) (integer) 2\n");
}

// Nested items line up under the parent's label, like redis-cli.
static void test_nested_arrays() {
    Value v = arr({str("x"), arr({str("y"), arr({num(1), num(2)})}), str("z")});
    CHECK(format_value(v) ==
          "1) \"x\"\n"
          "2) 1) \"y\"\n"
          "   2) 1) (integer) 1\n"
          "      2) (integer) 2\n"
          "3) \"z\"\n");
}

// Labels get wider past item 9, and nested items follow that width.
static void test_wide_labels() {
    std::vector<Value> items(9, num(0));
    items.push_back(arr({num(1), num(2)}));
    std::string out = format_value(arr(items));
    CHECK(out.find("10) 1) (integer) 1\n    2) (integer) 2\n") != std::string::npos);
}

int main() {
    RUN(test_scalars);
    RUN(test_doubles_print_shortest_exact_form);
    RUN(test_doubles_round_trip);
    RUN(test_string_escaping);
    RUN(test_arrays);
    RUN(test_nested_arrays);
    RUN(test_wide_labels);
    return check_summary();
}
