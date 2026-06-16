#pragma once
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#include <functional>
#include <unordered_map>
#include <queue>
#include <chrono>
#include <iostream>

#define MAX_EVENTS 1024

using Clock = std::chrono::system_clock;

struct TimerEvent {
    Clock::time_point expiry;
    int id;
    std::function<void()> callback;

    bool operator<(const TimerEvent& other) const {
        return expiry > other.expiry; // Min-heap
    }
};

class EventLoop {
private:
    int epoll_fd;
    std::unordered_map<int, std::function<void(uint32_t)>> handlers;
    std::priority_queue<TimerEvent> timers;
    int next_timer_id = 0;

    EventLoop() {
        epoll_fd = epoll_create1(0);
        if (epoll_fd == -1) {
            perror("epoll_create1");
            exit(EXIT_FAILURE);
        }
    }

public:
    static EventLoop& getInstance() {
        static EventLoop instance;
        return instance;
    }

    void add_fd(int fd, uint32_t events, std::function<void(uint32_t)> handler) {
        struct epoll_event ev;
        ev.events = events;
        ev.data.fd = fd;

        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev) == -1) {
            perror("epoll_ctl: add");
            exit(EXIT_FAILURE);
        }
        handlers[fd] = handler;
    }

    void modify_fd(int fd, uint32_t events) {
        struct epoll_event ev;
        ev.events = events;
        ev.data.fd = fd;
        if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, fd, &ev) == -1) {
            perror("epoll_ctl: mod");
        }
    }

    void remove_fd(int fd) {
        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
        handlers.erase(fd);
        close(fd);
    }

    int add_timer(int timeout_ms, std::function<void()> callback) {
        auto expiry = Clock::now() + std::chrono::milliseconds(timeout_ms);
        int id = ++next_timer_id;
        timers.push({expiry, id, callback});
        return id;
    }

    void run() {
        struct epoll_event events[MAX_EVENTS];
        while (true) {
            int timeout = -1;
            auto now = Clock::now();

            while (!timers.empty()) {
                if (timers.top().expiry <= now) {
                    auto cb = timers.top().callback;
                    timers.pop();
                    cb();
                } else {
                    auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(timers.top().expiry - now).count();
                    timeout = diff;
                    break;
                }
            }

            int nfds = epoll_wait(epoll_fd, events, MAX_EVENTS, timeout);
            if (nfds == -1) {
                if (errno == EINTR) continue;
                perror("epoll_wait");
                break;
            }

            for (int n = 0; n < nfds; ++n) {
                int fd = events[n].data.fd;
                uint32_t ev = events[n].events;
                if (handlers.count(fd)) {
                    handlers[fd](ev);
                }
            }
        }
    }
};

inline EventLoop& g_event_loop = EventLoop::getInstance();
