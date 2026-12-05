#include "chat.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <tuple>

namespace {
constexpr std::size_t queueLimit = 32;
constexpr auto idleTimeout = std::chrono::minutes(1);

auto orderKey(const Message& message) {
    return std::tie(message.sentAt, message.sender);
}
}

Chat::Chat(Conn& connection, Shared& shared, bool host)
    : connection_(connection), incoming_(host ? shared.toHost : shared.toClient),
      outgoing_(host ? shared.toClient : shared.toHost), host_(host) {}

bool Chat::canSubmit() const {
    // The host keeps one place available for relaying the next client message.
    return pending_.size() < queueLimit - (host_ ? 1 : 0);
}

std::optional<std::size_t> Chat::submit(std::string_view text, bool personal) {
    if (text.empty() || text.size() > textLimit || !canSubmit()) {
        throw std::invalid_argument("Недопустимый размер сообщения или очередь заполнена");
    }

    Message message{};
    message.sentAt = std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now().time_since_epoch()).count();
    message.wallTimeMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    message.sender = host_ ? Sender::host : Sender::client;
    message.personal = personal;
    message.size = static_cast<std::uint16_t>(text.size());
    std::memcpy(message.text, text.data(), text.size());
    pending_.push_back(message);

    if (host_) return remember(message);
    return std::nullopt;
}

std::optional<std::size_t> Chat::tick() {
    if (ackDeadline_) {
        if (takeIfReady(outgoing_.consumed)) {
            ackDeadline_.reset();
        } else if (Clock::now() >= *ackDeadline_) {
            throw std::system_error(ETIMEDOUT, std::generic_category(),
                                    "Нет подтверждения передачи за 5 секунд");
        }
    }

    std::optional<std::size_t> inserted;
    if ((!host_ || pending_.size() < queueLimit) && takeIfReady(incoming_.ready)) {
        Message message{};
        connection_.read(message);
        if (message.size == 0 || message.size > textLimit ||
            (message.sender != Sender::client &&
             (host_ || message.sender != Sender::host))) {
            throw std::runtime_error("Некорректное сообщение чата");
        }
        if (host_) {
            lastClientMessage_ = Clock::now();
            pending_.push_back(message);
        }
        inserted = remember(message);
        post(incoming_.consumed);
    }

    // Only one message per direction can be in flight in the kernel.
    if (!ackDeadline_ && !pending_.empty()) {
        connection_.write(pending_.front());
        post(outgoing_.ready);
        pending_.pop_front();
        ackDeadline_ = Clock::now() + syncTimeout;
    }
    return inserted;
}

bool Chat::clientIsInactive() const {
    return host_ && Clock::now() - lastClientMessage_ > idleTimeout;
}

std::size_t Chat::remember(const Message& message) {
    auto position = std::upper_bound(history_.begin(), history_.end(), message,
        [](const Message& value, const Message& existing) {
            return orderKey(value) < orderKey(existing);
        });
    const auto index = static_cast<std::size_t>(position - history_.begin());
    history_.insert(position, message);
    return index;
}
