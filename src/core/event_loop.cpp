#include <tensorserve/event_loop.hpp>

#include <stdexcept>
#include <cerrno>
#include <cstring>
#include <array>

#include <sys/eventfd.h>
#include <unistd.h>

namespace tensorserve {

EventLoop::EventLoop() {
    // EPOLL_CLOEXEC: close the epoll fd automatically if the process forks.
    // Prevents fd leaks into child processes.
    epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd_ < 0)
        throw std::runtime_error{"epoll_create1 failed"};

    // eventfd gives us a file descriptor we can write an integer to.
    // epoll can watch it — writing to it makes epoll_wait return immediately.
    // This is how stop() wakes up run() from another thread without a signal.
    stop_fd_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (stop_fd_ < 0) {
        ::close(epoll_fd_);
        throw std::runtime_error{"eventfd failed"};
    }

    // Register stop_fd_ with the epoll instance so we can detect it in run()
    epoll_event ev{};
    ev.events  = EPOLLIN;
    ev.data.fd = stop_fd_;
    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, stop_fd_, &ev) < 0) {
        ::close(stop_fd_);
        ::close(epoll_fd_);
        throw std::runtime_error{"epoll_ctl failed registering stop_fd"};
    }
}

EventLoop::~EventLoop() {
    ::close(stop_fd_);
    ::close(epoll_fd_);
}

void EventLoop::add(int fd, uint32_t events, EventHandler handler) {
    {
        std::lock_guard lock{handlers_mutex_};
        handlers_[fd] = std::move(handler);
    }

    epoll_event ev{};
    ev.events  = events;
    ev.data.fd = fd;
    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, fd, &ev) < 0)
        throw std::runtime_error{"epoll_ctl ADD failed"};
}

void EventLoop::modify(int fd, uint32_t events) {
    epoll_event ev{};
    ev.events  = events;
    ev.data.fd = fd;
    if (epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, fd, &ev) < 0)
        throw std::runtime_error{"epoll_ctl MOD failed"};
}

void EventLoop::remove(int fd) {
    // Since kernel 2.6.9, the event pointer can be null for EPOLL_CTL_DEL.
    epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);

    std::lock_guard lock{handlers_mutex_};
    handlers_.erase(fd);
}

void EventLoop::run() {
    running_.store(true, std::memory_order_relaxed);

    constexpr int MAX_EVENTS = 64;
    std::array<epoll_event, MAX_EVENTS> events;

    while (running_.load(std::memory_order_relaxed)) {
        // Block until at least one fd has activity. -1 timeout = wait forever.
        int n = epoll_wait(epoll_fd_, events.data(), MAX_EVENTS, -1);

        if (n < 0) {
            // EINTR means a signal interrupted the wait — not an error, retry.
            if (errno == EINTR) continue;
            break;
        }

        for (int i = 0; i < n; ++i) {
            int fd = events[i].data.fd;

            // stop_fd_ becoming readable means stop() was called
            if (fd == stop_fd_) {
                running_.store(false, std::memory_order_relaxed);
                break;
            }

            // Copy the handler under the lock, then call it outside the lock.
            // Calling an unknown function while holding a lock risks deadlock.
            EventHandler handler;
            {
                std::lock_guard lock{handlers_mutex_};
                auto it = handlers_.find(fd);
                if (it != handlers_.end()) handler = it->second;
            }

            if (handler) handler(events[i].events);
        }
    }
}

void EventLoop::stop() {
    // Write any nonzero value to stop_fd_. epoll_wait will see EPOLLIN on it
    // and run() will set running_ = false and exit the loop.
    const uint64_t val = 1;
    ::write(stop_fd_, &val, sizeof(val));
}

} // namespace tensorserve
