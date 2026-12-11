#include "chat_history.hpp"
#include <QApplication>
#include <QTextDocument>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const char* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        const auto timestamp = chat::now_ns();
        const chat::Message later{1, timestamp + 1'000'000'000, 0, -1, "later"};
        const chat::Message earlier{2, timestamp, 123, -1, "раньше <b>literal</b>"};
        chat::Events events;
        chat::ChatHistory history;
        events.push(later);
        for (const auto& event : events.take()) history.append(event);
        check(history.toPlainText().toStdString() == chat::display(later), "later message is already visible");
        events.push("STATUS connection active");
        events.push(earlier);
        for (const auto& event : events.take()) history.append(event);
        auto lines = history.toPlainText().split('\n');
        check(lines.size() == 3, "late message and intervening status retained");
        check(lines.first().toStdString() == chat::display(earlier), "late message inserted before newer message");
        check(history.toPlainText().contains(QString::fromStdString(chat::display(later))), "newer message retained");

        // All participants must converge despite receiving timestamp ties in different orders.
        const chat::Event first{"first", timestamp, 3}, second{"second", timestamp, 4}, third{"third", timestamp + 1, 5};
        chat::ChatHistory left, right;
        for (const auto& event : {third, second, first}) left.append(event);
        for (const auto& event : {first, third, second}) right.append(event);
        check(left.toPlainText() == "first\nsecond\nthird", "timestamp/sequence tie break");
        check(left.toPlainText() == right.toPlainText(), "different arrival orders converge");

        chat::ChatHistory bounded;
        for (int i = 0; i < chat::ChatHistory::max_rows + 2; ++i)
            bounded.append({std::to_string(i), i + 1, static_cast<std::uint64_t>(i + 1)});
        check(bounded.document()->blockCount() == chat::ChatHistory::max_rows, "bounded history size");
        check(bounded.toPlainText().split('\n').first() == "2", "oldest history rows evicted");
        bounded.append({"inserted in middle", 2500, 10000});
        check(bounded.toPlainText().contains("2499\ninserted in middle\n2500"), "late insert after eviction");
        check(bounded.toPlainText().split('\n').first() == "3", "retention applies after middle insertion");
        const auto retained = bounded.toPlainText();
        bounded.append({"outside retained history", 1, 10001});
        check(bounded.toPlainText() == retained, "history retention evicts only oldest row");
        bounded.append({"tail", 6000, 10002});
        check(bounded.toPlainText().endsWith("\ntail"), "append works after late insertions");
        check(bounded.document()->blockCount() == chat::ChatHistory::max_rows, "row indices remain consistent");
        std::cout << checks << " history checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
