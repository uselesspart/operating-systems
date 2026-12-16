#include "game.hpp"
#include <algorithm>
#include <cstdlib>
#include <stdexcept>

Game::Game(int kids) {
    if (kids < 1 || kids > 64) throw std::invalid_argument("Количество козлят должно быть от 1 до 64");
    kids_.reserve(static_cast<std::size_t>(kids));
    for (int i = 1; i <= kids; ++i) kids_.push_back(KidState{i, true, 0});
}

RoundResult Game::PlayRound(int wolf_roll, const std::vector<int>& rolls) {
    if (wolf_roll < 1 || wolf_roll > 100) throw std::invalid_argument("Число волка должно быть от 1 до 100");
    if (rolls.size() != kids_.size()) throw std::invalid_argument("Получено неверное количество бросков");
    ++round_;
    RoundResult result;
    result.round = round_;
    result.wolf_roll = wolf_roll;
    const int alive_before = static_cast<int>(std::count_if(kids_.begin(), kids_.end(), [](const KidState& k) { return k.alive; }));
    const int hide_limit = 70 / static_cast<int>(kids_.size());
    const int revive_limit = 20 / static_cast<int>(kids_.size());
    for (std::size_t i = 0; i < kids_.size(); ++i) {
        KidState& kid = kids_[i];
        const int max_roll = kid.alive ? 100 : 50;
        if (rolls[i] < 1 || rolls[i] > max_roll) throw std::invalid_argument("Недопустимый бросок козлёнка " + std::to_string(kid.id));
        kid.last_roll = rolls[i];
        if (kid.alive) {
            if (std::abs(rolls[i] - wolf_roll) <= hide_limit) {
                ++result.hidden;
                result.details.push_back("Козлёнок " + std::to_string(kid.id) + ": " + std::to_string(rolls[i]) + " — спрятался");
            } else {
                kid.alive = false;
                ++result.caught;
                result.details.push_back("Козлёнок " + std::to_string(kid.id) + ": " + std::to_string(rolls[i]) + " — попался");
            }
        } else if (std::abs(rolls[i] - wolf_roll) <= revive_limit) {
            kid.alive = true;
            result.details.push_back("Козлёнок " + std::to_string(kid.id) + ": " + std::to_string(rolls[i]) + " — воскрес");
        } else {
            result.details.push_back("Козлёнок " + std::to_string(kid.id) + ": " + std::to_string(rolls[i]) + " — мёртв");
        }
    }
    result.alive_count = static_cast<int>(std::count_if(kids_.begin(), kids_.end(), [](const KidState& k) { return k.alive; }));
    result.dead = static_cast<int>(kids_.size()) - result.alive_count;
    all_dead_streak_ = (result.alive_count == 0) ? all_dead_streak_ + 1 : 0;
    result.finished = all_dead_streak_ >= 2;
    (void)alive_before;
    return result;
}
std::size_t Game::KidCount() const noexcept { return kids_.size(); }
const std::vector<KidState>& Game::Kids() const noexcept { return kids_; }
