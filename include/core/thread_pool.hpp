#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace aphelio::core {

// Lightweight persistent thread pool tailored for per-frame row-parallel rendering.
// Worker threads stay alive across frames to avoid OS thread-spawn overhead.
class ThreadPool {
public:
    explicit ThreadPool(std::size_t thread_count = std::thread::hardware_concurrency())
        : count_(thread_count == 0 ? 1 : thread_count) {
        if (count_ > 1) {
            workers_.reserve(count_ - 1);
            for (std::size_t i = 0; i < count_ - 1; ++i) {
                workers_.emplace_back([this]() { worker_loop(); });
            }
        }
    }

    ~ThreadPool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            ++epoch_;
        }
        cv_work_.notify_all();
        for (auto& t : workers_) {
            if (t.joinable()) {
                t.join();
            }
        }
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    [[nodiscard]] std::size_t thread_count() const noexcept { return count_; }

    // Executes `fn(index)` for every index in [begin, end), dynamically claiming
    // chunks so threads stay balanced even when some rows (near the black hole) cost more.
    template <typename Fn>
    void parallel_for(std::size_t begin, std::size_t end, Fn&& fn, std::size_t chunk_size = 4) {
        if (begin >= end) {
            return;
        }
        if (count_ == 1 || (end - begin) <= chunk_size) {
            for (std::size_t i = begin; i < end; ++i) {
                fn(i);
            }
            return;
        }

        next_index_.store(begin, std::memory_order_relaxed);
        remaining_.store(count_, std::memory_order_relaxed);
        end_index_ = end;
        chunk_size_ = chunk_size;
        current_task_ = [this, &fn]() {
            while (true) {
                const std::size_t start = next_index_.fetch_add(chunk_size_, std::memory_order_relaxed);
                if (start >= end_index_) {
                    break;
                }
                const std::size_t stop = std::min(start + chunk_size_, end_index_);
                for (std::size_t i = start; i < stop; ++i) {
                    fn(i);
                }
            }
        };

        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++epoch_;
        }
        cv_work_.notify_all();

        // Calling thread participates in the work too (no wasted core).
        current_task_();

        if (remaining_.fetch_sub(1, std::memory_order_acq_rel) > 1) {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_done_.wait(lock, [this]() {
                return remaining_.load(std::memory_order_acquire) == 0;
            });
        }
    }

private:
    void worker_loop() {
        std::size_t seen_epoch = 0;
        while (true) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_work_.wait(lock, [this, seen_epoch]() {
                    return stopping_ || epoch_ != seen_epoch;
                });
                if (stopping_) {
                    return;
                }
                seen_epoch = epoch_;
            }

            current_task_();

            if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                std::lock_guard<std::mutex> lock(mutex_);
                cv_done_.notify_one();
            }
        }
    }

    std::size_t count_ = 1;
    std::vector<std::thread> workers_;

    std::mutex mutex_;
    std::condition_variable cv_work_;
    std::condition_variable cv_done_;
    std::size_t epoch_ = 0;
    bool stopping_ = false;

    std::function<void()> current_task_;
    std::atomic<std::size_t> next_index_{0};
    std::atomic<std::size_t> remaining_{0};
    std::size_t end_index_ = 0;
    std::size_t chunk_size_ = 4;
};

}  // namespace aphelio::core
