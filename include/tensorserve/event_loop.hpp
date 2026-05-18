#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>

#include <sys/epoll.h>

namespace tensorserve {

class EventLoop {
public:
    // Called when a watched fd has activity. Receives the epoll event flags
    // (EPOLLIN, EPOLLOUT, EPOLLERR, etc.) so the handler knows what happened.
    using EventHandler = std::function<void(uint32_t events)>;

    EventLoop();
    ~EventLoop();

    EventLoop(const EventLoop&)            = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    // Register an fd with the loop. Handler is called on the loop thread.
    void add(int fd, uint32_t events, EventHandler handler);

    // Update the event mask for an already-registered fd.
    void modify(int fd, uint32_t events);

    // Stop watching an fd and remove its handler.
    void remove(int fd);

    // Block and dispatch events until stop() is called.
    void run();

    // Wake up run() from any thread and cause it to return.
    void stop();

    bool running() const { return running_.load(std::memory_order_relaxed); }

private:
    int epoll_fd_;  // the epoll instance
    int stop_fd_;   // eventfd — writing to this wakes up epoll_wait

    std::unordered_map<int, EventHandler> handlers_;
    std::mutex                            handlers_mutex_;

    std::atomic<bool> running_{false};
};

} // namespace tensorserve
