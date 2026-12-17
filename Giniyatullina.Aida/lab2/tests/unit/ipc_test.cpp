#include "ipc.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "test_harness.hpp"

namespace lab2 {

const char* transportName() {
    return "unit";
}

}  // namespace lab2

namespace {

template <typename Function>
bool timedOut(Function operation) {
    try {
        operation();
    } catch (const lab2::TimeoutError&) {
        return true;
    }
    return false;
}

}  // namespace

LAB2_TEST(EmptyPipeReadTimesOut) {
    int descriptors[2]{};
    CHECK_EQ(pipe2(descriptors, O_NONBLOCK | O_CLOEXEC), 0);
    lab2::Fd input(descriptors[0]);
    lab2::Fd output(descriptors[1]);
    char byte = 0;
    CHECK(timedOut([&] {
        lab2::readAll(input.get(), &byte, 1, lab2::Clock::now() + std::chrono::milliseconds(100));
    }));
}

LAB2_TEST(FullPipeWriteTimesOutInsteadOfBlocking) {
    int descriptors[2]{};
    CHECK_EQ(pipe2(descriptors, O_NONBLOCK | O_CLOEXEC), 0);
    lab2::Fd input(descriptors[0]);
    lab2::Fd output(descriptors[1]);

    const std::vector<char> block(4096, 'x');
    while (write(output.get(), block.data(), block.size()) > 0) {
    }
    CHECK_EQ(errno, EAGAIN);

    const char byte = 'y';
    CHECK(timedOut([&] {
        lab2::writeAll(output.get(), &byte, 1,
                       lab2::Clock::now() + std::chrono::milliseconds(100));
    }));
}

LAB2_TEST(SemaphoreWaitTimesOut) {
    const std::string name =
        "/lab2-unit-" + std::to_string(static_cast<long>(getpid())) + "-timeout";
    lab2::NamedSemaphore semaphore(name, true);
    CHECK(timedOut([&] {
        semaphore.wait(lab2::Clock::now() + std::chrono::milliseconds(100));
    }));
}

LAB2_TEST(SemaphorePostReleasesWaiter) {
    const std::string name =
        "/lab2-unit-" + std::to_string(static_cast<long>(getpid())) + "-post";
    lab2::NamedSemaphore semaphore(name, true);
    semaphore.post();
    semaphore.wait(lab2::Clock::now() + std::chrono::seconds(1));
    CHECK(true);
}