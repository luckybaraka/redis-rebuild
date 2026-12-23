// How long DEL of a big sorted set blocks the event loop, with and
// without the thread pool.
//
// The time measured is only what the caller (the event loop) waits for.
// With the pool the members are still freed, just on a worker.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <string>
#include <vector>

#include "commands.h"
#include "thread_pool.h"

static double now_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

static void run(Database &db, std::vector<std::string> cmd) {
    Buffer out;
    run_command(db, cmd, out);
}

static double time_del(Database &db, int members) {
    for (int i = 0; i < members; i++) {
        run(db, {"zadd", "big", std::to_string(i), "member:" + std::to_string(i)});
    }
    double start = now_ms();
    run(db, {"del", "big"});
    return now_ms() - start;
}

int main(int argc, char **argv) {
    int members = argc > 1 ? atoi(argv[1]) : 1000000;
    {
        Database db;
        printf("DEL of %d-member sorted set, inline:      %8.2f ms\n", members,
               time_del(db, members));
    }
    {
        ThreadPool pool;
        thread_pool_start(&pool, 4);
        Database db;
        db.pool = &pool;
        printf("DEL of %d-member sorted set, thread pool: %8.2f ms\n", members,
               time_del(db, members));
        thread_pool_stop(&pool);
    }
    return 0;
}
