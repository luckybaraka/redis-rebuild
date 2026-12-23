#include <unistd.h>

#include <atomic>
#include <mutex>
#include <set>
#include <thread>

#include "check.h"
#include "thread_pool.h"

static std::atomic<int> g_done(0);

static void count_job(void *) {
    g_done++;
}

static void test_runs_every_job() {
    ThreadPool pool;
    thread_pool_start(&pool, 4);
    g_done = 0;
    for (int i = 0; i < 10000; i++) {
        thread_pool_queue(&pool, count_job, nullptr);
    }
    thread_pool_stop(&pool);
    CHECK_EQ(g_done.load(), 10000);
}

// Stopping waits for queued work instead of dropping it: a dropped job
// here would be memory that never gets freed.
static void slow_job(void *) {
    usleep(1000);
    g_done++;
}

static void test_stop_drains_the_queue() {
    ThreadPool pool;
    thread_pool_start(&pool, 2);
    g_done = 0;
    for (int i = 0; i < 50; i++) {
        thread_pool_queue(&pool, slow_job, nullptr);
    }
    thread_pool_stop(&pool);  // returns long before 50 ms would have passed
    CHECK_EQ(g_done.load(), 50);
}

struct ThreadIds {
    std::mutex mu;
    std::set<std::thread::id> ids;
};

static void record_thread(void *arg) {
    ThreadIds *seen = (ThreadIds *)arg;
    usleep(200);  // long enough that one worker cannot take every job
    std::lock_guard<std::mutex> lock(seen->mu);
    seen->ids.insert(std::this_thread::get_id());
}

// Jobs run on the workers, never on the thread that queued them, and the
// load spreads over more than one worker.
static void test_jobs_run_on_workers() {
    ThreadPool pool;
    thread_pool_start(&pool, 4);
    ThreadIds seen;
    for (int i = 0; i < 200; i++) {
        thread_pool_queue(&pool, record_thread, &seen);
    }
    thread_pool_stop(&pool);
    CHECK(seen.ids.count(std::this_thread::get_id()) == 0);
    CHECK(seen.ids.size() > 1);
    CHECK(seen.ids.size() <= 4);
}

static void test_stop_with_nothing_queued() {
    ThreadPool pool;
    thread_pool_start(&pool, 3);
    thread_pool_stop(&pool);
    CHECK(pool.threads.empty());
}

int main() {
    RUN(test_runs_every_job);
    RUN(test_stop_drains_the_queue);
    RUN(test_jobs_run_on_workers);
    RUN(test_stop_with_nothing_queued);
    return check_summary();
}
