#include <iostream>
#include <thread>
#include <chrono>

#include <tensorserve/event_loop.hpp>

int main() {
    tensorserve::EventLoop loop;

    std::cout << "EventLoop created, starting...\n";

    // Stop the loop after 1 second from a background thread
    std::thread stopper([&loop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::cout << "Calling stop()...\n";
        loop.stop();
    });

    loop.run();   // blocks until stop() fires

    stopper.join();
    std::cout << "EventLoop exited cleanly\n";
    return 0;
}
