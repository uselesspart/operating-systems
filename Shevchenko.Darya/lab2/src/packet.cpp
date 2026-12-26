#include "packet.h"
#include <chrono>

long long Packet::nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string Packet::serialize() const {
    std::string out;
    out.reserve(32 + text.size());
    out += sender;    out += '|';
    out += recipient; out += '|';
    out += kind;      out += '|';
    out += std::to_string(sentMs);
    out += '|';
    out += text;      // текст не содержит '\n'
    return out;
}

std::optional<Packet> Packet::parse(const std::string& line) {
    size_t p1 = line.find('|');
    if (p1 == std::string::npos || p1 != 1) return std::nullopt;
    size_t p2 = line.find('|', p1 + 1);
    if (p2 == std::string::npos || p2 - p1 != 2) return std::nullopt;
    size_t p3 = line.find('|', p2 + 1);
    if (p3 == std::string::npos || p3 - p2 != 2) return std::nullopt;
    size_t p4 = line.find('|', p3 + 1);
    if (p4 == std::string::npos) return std::nullopt;

    Packet p;
    p.sender = line[0];
    p.recipient = line[p1 + 1];
    p.kind = line[p2 + 1];

    if (p.sender != 'H' && p.sender != 'C') return std::nullopt;
    if (p.recipient != 'H' && p.recipient != 'C' && p.recipient != 'A') return std::nullopt;
    if (p.kind != 'T' && p.kind != 'B') return std::nullopt;

    try { p.sentMs = std::stoll(line.substr(p3 + 1, p4 - p3 - 1)); }
    catch (...) { return std::nullopt; }

    p.text = line.substr(p4 + 1);
    return p;
}

bool Packet::visibleTo(char viewer) const {
    if (recipient == 'A') return true;
    return sender == viewer || recipient == viewer;
}