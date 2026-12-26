#pragma once
#include <optional>
#include <string>

// Протокол — одна строка:
//   <sender>|<recipient>|<kind>|<sentMs>|<text>\n
// sender:    'H' (host), 'C' (client)
// recipient: 'H', 'C', 'A' (all)
// kind:      'T' (text), 'B' (bye)
struct Packet {
    char sender = 'H';
    char recipient = 'A';
    char kind = 'T';
    long long sentMs = 0;
    std::string text;

    std::string serialize() const;
    static std::optional<Packet> parse(const std::string& line);
    bool visibleTo(char viewer) const;
    static long long nowMs();
};