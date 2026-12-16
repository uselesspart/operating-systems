#include "game.hpp"
#include <cassert>

int main() {
    Game game(1);
    RoundResult first = game.PlayRound(10, {20});
    assert(first.hidden == 1 && first.alive_count == 1 && !first.finished);
    RoundResult second = game.PlayRound(10, {90});
    assert(second.caught == 1 && second.dead == 1 && !second.finished);
    RoundResult third = game.PlayRound(10, {50});
    assert(third.dead == 1 && third.finished);

    Game revival(1);
    (void)revival.PlayRound(10, {90});
    RoundResult revived = revival.PlayRound(10, {10});
    assert(revived.alive_count == 1 && revived.dead == 0 && !revived.finished);
    return 0;
}
