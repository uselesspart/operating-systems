#include "check.hpp"
#include "chat_log.h"

#include <cstddef>
#include <string>
#include <vector>

int main() {
    ChatLog log;
    log.add(300, 2, 1, "third");
    log.add(100, 1, 1, "first");
    log.add(200, 2, 2, "second");
    log.add(150, 1, 2, "middle");

    std::vector<std::string> lines = log.lines();
    CHECK_EQ(lines.size(), static_cast<std::size_t>(4));
    CHECK_EQ(lines[0], std::string("first"));
    CHECK_EQ(lines[1], std::string("middle"));
    CHECK_EQ(lines[2], std::string("second"));
    CHECK_EQ(lines[3], std::string("third"));

    log.add(400, 2, 3, "client");
    log.add(400, 1, 3, "host");
    lines = log.lines();
    CHECK_EQ(lines[4], std::string("host"));
    CHECK_EQ(lines[5], std::string("client"));

    log.clear();
    CHECK(log.lines().empty());

    return finishTests();
}
