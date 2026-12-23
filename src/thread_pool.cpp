#include "thread_pool.h"

static void worker(ThreadPool *pool) {
    while (true) {
        Work work;
        {
            std::unique_lock<std::mutex> lock(pool->mu);
            // A loop, not an if: wakeups can be spurious, and another
            // worker may have taken the job first.
            pool->ready.wait(lock, [pool] { return !pool->queue.empty() || pool->stopping; });
            if (pool->queue.empty()) {
                return;  // stopping, and nothing left to do
            }
            work = pool->queue.front();
            pool->queue.pop_front();
        }
        work.fn(work.arg);  // outside the lock, so producers are never held up
    }
}

void thread_pool_start(ThreadPool *pool, size_t num_threads) {
    for (size_t i = 0; i < num_threads; i++) {
        pool->threads.emplace_back(worker, pool);
    }
}

void thread_pool_queue(ThreadPool *pool, void (*fn)(void *), void *arg) {
    {
        std::lock_guard<std::mutex> lock(pool->mu);
        pool->queue.push_back(Work{fn, arg});
    }
    pool->ready.notify_one();
}

void thread_pool_stop(ThreadPool *pool) {
    {
        std::lock_guard<std::mutex> lock(pool->mu);
        pool->stopping = true;
    }
    pool->ready.notify_all();
    for (std::thread &t : pool->threads) {
        t.join();
    }
    pool->threads.clear();
}
