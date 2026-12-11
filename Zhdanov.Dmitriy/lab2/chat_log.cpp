#include "chat_log.h"

#include <algorithm>

bool ChatLog::earlier(const Entry& left, const Entry& right) {
    if (left.timestamp != right.timestamp) {
        return left.timestamp < right.timestamp;
    }
    if (left.senderId != right.senderId) {
        return left.senderId < right.senderId;
    }
    return left.sequence < right.sequence;
}

void ChatLog::add(std::int64_t timestamp, int senderId, std::uint32_t sequence,
                  const std::string& line) {
    Entry entry {};
    entry.timestamp = timestamp;
    entry.senderId = senderId;
    entry.sequence = sequence;
    entry.line = line;
    entries_.push_back(entry);
    std::sort(entries_.begin(), entries_.end(), earlier);
}

std::vector<std::string> ChatLog::lines() const {
    std::vector<std::string> result;
    result.reserve(entries_.size());
    for (const Entry& entry : entries_) {
        result.push_back(entry.line);
    }
    return result;
}

void ChatLog::clear() {
    entries_.clear();
}
