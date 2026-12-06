#include "protocol.h"

#include <chrono>
#include <cstring>
#include <ctime>

namespace {

std::int64_t currentTime() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string formatTime(std::int64_t milliseconds) {
    std::time_t seconds = static_cast<std::time_t>(milliseconds / 1000);
    std::tm broken {};
    localtime_r(&seconds, &broken);
    char buffer[16];
    std::strftime(buffer, sizeof buffer, "%H:%M:%S", &broken);
    return buffer;
}

}

Message makeMessage(MessageType type, std::int32_t senderPid, std::uint32_t senderId,
                    std::uint32_t recipientId, std::uint32_t sequence,
                    const std::string& text) {
    Message message {};
    message.type = type;
    message.senderPid = senderPid;
    message.senderId = senderId;
    message.recipientId = recipientId;
    message.sequence = sequence;
    message.timestamp = currentTime();

    std::size_t length = text.size();
    if (length >= kMessageTextSize) {
        length = kMessageTextSize - 1;
    }
    if (length > 0) {
        std::memcpy(message.text, text.data(), length);
    }
    message.text[length] = '\0';
    return message;
}

bool validMessage(const Message& message) {
    if (message.senderPid <= 0) {
        return false;
    }
    if (message.senderId != kHostId && message.senderId != kClientId) {
        return false;
    }
    if (std::memchr(message.text, '\0', kMessageTextSize) == nullptr) {
        return false;
    }

    switch (message.type) {
    case MessageType::Join:
        return message.senderId == kClientId && message.recipientId == kHostId;
    case MessageType::Leave:
        return message.recipientId == kHostId || message.recipientId == kClientId ||
               message.recipientId == kEveryoneId;
    case MessageType::General:
        return message.recipientId == kEveryoneId && message.text[0] != '\0';
    case MessageType::Private:
        if (message.text[0] == '\0') {
            return false;
        }
        if (message.senderId == kHostId) {
            return message.recipientId == kClientId;
        }
        return message.recipientId == kHostId;
    }
    return false;
}

const char* messageTypeName(MessageType type) {
    switch (type) {
    case MessageType::Join:
        return "join";
    case MessageType::Leave:
        return "leave";
    case MessageType::General:
        return "general";
    case MessageType::Private:
        return "private";
    }
    return "unknown";
}

std::string formatMessage(const Message& message) {
    std::string line = "[" + formatTime(message.timestamp) + "] ";
    if (message.type == MessageType::Join) {
        line += "[система] клиент присоединился";
        return line;
    }
    if (message.type == MessageType::Leave) {
        line += "[система] клиент завершил сеанс";
        return line;
    }

    line += message.type == MessageType::Private ? "[лично] " : "[общее] ";
    line += message.senderId == kHostId ? "хост" : "клиент";
    line += ": ";
    line += message.text;
    return line;
}
