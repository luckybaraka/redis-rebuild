// Minimal test helpers. Each test file has its own main() that calls
// RUN(test_name) for every test and returns check_summary().
#pragma once

#include <stdio.h>
#include <string.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))

#define RUN(test)                          \
    do {                                   \
        int before = g_failures;           \
        test();                            \
        fprintf(stderr, "%s %s\n",         \
                g_failures == before ? "ok  " : "FAIL", #test); \
    } while (0)

static inline int check_summary() {
    fprintf(stderr, "%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
