#include "core/PlayMedals.hpp"

#include <cassert>

int main() {
    using namespace switchu::medals;
    constexpr std::uint64_t h = 3600;

    // Nothing played: no medals, level 1.
    auto none = summarize({{1, 0}});
    assert(none.games.empty() && none.points == 0 && none.level() == 1);

    // 12 h and 30 min: the first game earns 1 h and 10 h (two bronze), the
    // second nothing; 12 h in all earns "10 hours in all" (bronze).
    auto s = summarize({{2, h / 2}, {1, 12 * h}});
    assert(s.games.size() == 2 && s.games.front().titleId == 1);
    assert(s.totalSeconds == 12 * h + h / 2);
    assert(s.medals[0] == 3 && s.medals[1] == 0 && s.medals[2] == 0);
    assert(s.points == 30 && s.level() == 1);

    // A 100 h game: all five of its own (2 bronze, 2 silver, 1 gold) plus
    // 10 h and 100 h in all (bronze, silver).
    auto big = summarize({{7, 100 * h}});
    assert(big.medals[0] == 3 && big.medals[1] == 3 && big.medals[2] == 1);
    assert(big.points == 3 * 10 + 3 * 25 + 50 && big.level() == 2);

    // Five different games played.
    auto five = summarize({{1, 60}, {2, 60}, {3, 60}, {4, 60}, {5, 60}});
    assert(five.progress(kOverall[4]) == 5 && five.medals[0] == 1);
    return 0;
}
