#include "chat_history.hpp"
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>

namespace chat {
ChatHistory::ChatHistory(QWidget* parent) : QPlainTextEdit(parent) {
    setReadOnly(true);
    setMaximumBlockCount(max_rows);
    setObjectName("history");
}
void ChatHistory::append(const Event& event) {
    // sequence breaks timestamp ties consistently on every participant's screen.
    const Key key{event.timestamp, event.sequence};
    const auto position = std::upper_bound(order_.begin(), order_.end(), key);
    const auto row = static_cast<int>(position - order_.begin());
    const bool at_end = position == order_.end();
    order_.insert(position, key);
    const auto text = QString::fromStdString(event.text);
    if (at_end) appendPlainText(text);
    else {
        QTextCursor cursor(document()->findBlockByNumber(row));
        cursor.insertText(text + '\n');
    }
    // QPlainTextEdit evicts the oldest block when its retention limit is reached.
    if (order_.size() > static_cast<std::size_t>(max_rows)) order_.erase(order_.begin());
}
} // namespace chat
