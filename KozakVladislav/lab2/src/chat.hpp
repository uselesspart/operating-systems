#pragma once

#include "ipc.hpp"

#include <deque>
#include <optional>
#include <string_view>
#include <vector>

class Chat {
public:
    Chat(Conn& connection, Shared& shared, bool host);

    bool canSubmit() const;
    std::optional<std::size_t> submit(std::string_view text, bool personal);
    std::optional<std::size_t> tick();
    bool clientIsInactive() const;

    const std::vector<Message>& history() const { return history_; }

private:
    std::size_t remember(const Message& message);

    Conn& connection_;
    Direction& incoming_;
    Direction& outgoing_;
    bool host_;
    std::deque<Message> pending_;
    std::vector<Message> history_;
    std::optional<Clock::time_point> ackDeadline_;
    Clock::time_point lastClientMessage_ = Clock::now();
};
