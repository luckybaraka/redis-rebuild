#pragma once

#include <stddef.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

// A fixed set of worker threads taking jobs from a shared queue. The event
// loop is the producer: queueing never blocks it for longer than a lock.
struct Work {
    void (*fn)(void *) = nullptr;
    void *arg = nullptr;
};

struct ThreadPool {
    std::vector<std::thread> threads;
    std::deque<Work> queue;
    std::mutex mu;                  // guards queue and stopping
    std::condition_variable ready;  // signalled when work arrives or on stop
    bool stopping = false;
};

void thread_pool_start(ThreadPool *pool, size_t num_threads);
// Hand fn(arg) to a worker. Ownership of arg passes to that job.
void thread_pool_queue(ThreadPool *pool, void (*fn)(void *), void *arg);
// Finish every queued job, then stop and join the workers.
void thread_pool_stop(ThreadPool *pool);
