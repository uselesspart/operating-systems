#pragma once

#include "chat.hpp"
#include <QPlainTextEdit>
#include <utility>

namespace chat {
// Delivery order is not send order: late arrivals are inserted into the history.
class ChatHistory final : public QPlainTextEdit {
public:
    static constexpr int max_rows = 5000;
    explicit ChatHistory(QWidget* parent = nullptr);
    void append(const Event& event);
private:
    using Key = std::pair<std::int64_t, std::uint64_t>;
    std::vector<Key> order_;
};
} // namespace chat
