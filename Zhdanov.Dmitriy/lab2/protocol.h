#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

constexpr std::size_t kMessageTextSize = 512;
constexpr std::uint32_t kEveryoneId = 0;
constexpr std::uint32_t kHostId = 1;
constexpr std::uint32_t kClientId = 2;

enum class MessageType : std::uint32_t {
    Join = 1,
    Leave = 2,
    General = 3,
    Private = 4
};

struct Message {
    MessageType type;
    std::int32_t senderPid;
    std::uint32_t senderId;
    std::uint32_t recipientId;
    std::uint32_t sequence;
    std::int64_t timestamp;
    char text[kMessageTextSize];
};

Message makeMessage(MessageType type, std::int32_t senderPid, std::uint32_t senderId,
                    std::uint32_t recipientId, std::uint32_t sequence,
                    const std::string& text);
bool validMessage(const Message& message);
const char* messageTypeName(MessageType type);
std::string formatMessage(const Message& message);
