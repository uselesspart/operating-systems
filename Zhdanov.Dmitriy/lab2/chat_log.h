#pragma once

#include <cstdint>
#include <string>
#include <vector>

class ChatLog {
public:
    void add(std::int64_t timestamp, int senderId, std::uint32_t sequence,
             const std::string& line);
    std::vector<std::string> lines() const;
    void clear();

private:
    struct Entry {
        std::int64_t timestamp;
        int senderId;
        std::uint32_t sequence;
        std::string line;
    };

    static bool earlier(const Entry& left, const Entry& right);

    std::vector<Entry> entries_;
};
