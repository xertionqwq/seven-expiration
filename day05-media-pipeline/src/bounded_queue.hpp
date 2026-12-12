#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <utility>

// 基于标准库 mutex + condition_variable + deque 的有界阻塞队列：
// - 队满时 push 阻塞生产者，形成向上游传导的背压（Backpressure）
// - close() 后仍允许消费者排空队列内剩余全部元素，全部取空后 pop 才返回 false
template <typename T>
class BoundedQueue {
 public:
  struct Stats {
    size_t capacity = 0;
    size_t peak_size = 0;
    uint64_t total_pushed = 0;
    uint64_t total_popped = 0;
    uint64_t push_blocks = 0;
    double push_wait_ms = 0.0;
    uint64_t pop_waits = 0;
    double pop_wait_ms = 0.0;
  };

  explicit BoundedQueue(size_t capacity)
      : capacity_(std::max<size_t>(1, capacity)) {
    stats_.capacity = capacity_;
  }

  BoundedQueue(const BoundedQueue&) = delete;
  BoundedQueue& operator=(const BoundedQueue&) = delete;

  bool push(T item) {
    std::unique_lock<std::mutex> lock(mu_);
    if (!closed_ && q_.size() >= capacity_) {
      ++stats_.push_blocks;
      const auto t0 = std::chrono::steady_clock::now();
      // 生产者入队背压, 当容量满时阻塞在此处
      not_full_.wait(lock, [this] { return closed_ || q_.size() < capacity_; });
      const auto t1 = std::chrono::steady_clock::now();
      stats_.push_wait_ms +=
          std::chrono::duration<double, std::milli>(t1 - t0).count();
    }
    if (closed_) { // 醒来发现需要关闭, 直接返回
      return false;
    }
    q_.push_back(std::move(item)); // 转移
    ++stats_.total_pushed;
    if (q_.size() > stats_.peak_size) {
      stats_.peak_size = q_.size();
    }
    lock.unlock();
    not_empty_.notify_one(); // 通知一个消费者进行消费
    return true;
  }

  bool pop(T& out) {
    std::unique_lock<std::mutex> lock(mu_);
    if (!closed_ && q_.empty()) {
      ++stats_.pop_waits;
      const auto t0 = std::chrono::steady_clock::now();
      // 消费者消费出队, 当没有数据消费时阻塞在此处
      not_empty_.wait(lock, [this] { return closed_ || !q_.empty(); });
      const auto t1 = std::chrono::steady_clock::now();
      stats_.pop_wait_ms +=
          std::chrono::duration<double, std::milli>(t1 - t0).count();
    }
    if (q_.empty()) { // 直到空了才返回, 防止未排空的包!
      return false;
    }
    out = std::move(q_.front()); // 转移
    q_.pop_front();
    ++stats_.total_popped;
    lock.unlock();
    not_full_.notify_one(); // 通知一个生成者进行入队, 解除背压
    
    
    
    
    
    
    
    
    
    return true;
  }

  void close() {
    {
      std::lock_guard<std::mutex> lock(mu_);
      closed_ = true;
    }
    not_empty_.notify_all();
    not_full_.notify_all();
  }

  Stats stats() const {
    std::lock_guard<std::mutex> lock(mu_);
    return stats_;
  }

 private:
  size_t capacity_; // 有界
  mutable std::mutex mu_; // 一把锁锁三个共享区
  std::condition_variable not_full_; // 管入队背压
  std::condition_variable not_empty_; // 管出队消费
  std::deque<T> q_; // 数据队列, 共享区
  bool closed_{false}; // 是否关闭, 共享区
  Stats stats_; // 当前队列状态, 共享区
};
