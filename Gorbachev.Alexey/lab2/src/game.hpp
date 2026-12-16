#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct KidState {
    int id{};
    bool alive{true};
    int last_roll{};
};
struct RoundResult {
    int round{};
    int wolf_roll{};
    int alive_count{};
    int hidden{};
    int caught{};
    int dead{};
    std::vector<std::string> details;
    bool finished{};
};

class Game {
public:
    explicit Game(int kids);
    RoundResult PlayRound(int wolf_roll, const std::vector<int>& rolls);
    std::size_t KidCount() const noexcept;
    const std::vector<KidState>& Kids() const noexcept;
private:
    std::vector<KidState> kids_;
    int round_{0};
    int all_dead_streak_{0};
};
