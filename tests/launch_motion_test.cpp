#include "widgets/LaunchMotion.hpp"
#include <cassert>
#include <cstdio>
#include <set>

static void inOrder(const LaunchTimes& t) {
    assert(t.click < t.close[2] && t.close[0] <= t.close[1] && t.close[1] < t.close[2] && t.close[2] < t.close[3]);
    assert(t.close[3] < t.total); // black by the time the game opens
}

int main() {
    for (const auto kind : {LaunchKind::Card, LaunchKind::Box, LaunchKind::Disc}) {
        const auto all = launchMotionsOf(kind);
        assert(all.back() == LaunchMotion::Random);
        for (int chosen = -1; chosen < 12; ++chosen) { // a broken config too
            std::set<LaunchMotion> seen;
            for (std::uint64_t dice = 0; dice < 40; ++dice) {
                const auto m = pickLaunchMotion(kind, static_cast<LaunchMotion>(chosen), dice);
                assert(m != LaunchMotion::Random && std::find(all.begin(), all.end(), m) != all.end());
                seen.insert(m);
            }
            assert(seen.size() == (chosen == static_cast<int>(LaunchMotion::Random) ? all.size() - 1 : 1)); // all come up
        }
        for (const auto m : all) {
            if (m == LaunchMotion::Random) continue;
            inOrder(launchTimes(m));
            if (clicksIn(kind, m)) assert(launchTimes(m).click > 0.f);
            if (kind != LaunchKind::Box) inOrder(launchTimes(LaunchMotion::Open, m)); // out of a box
        }
    }
    // The sound, only where there is a click.
    assert(!clicksIn(LaunchKind::Card, LaunchMotion::Fall) && launchTimes(LaunchMotion::Open, LaunchMotion::Fall).click < 0.f);
    assert(clicksIn(LaunchKind::Card, LaunchMotion::Click) && clicksIn(LaunchKind::Card, LaunchMotion::Middle));
    assert(!clicksIn(LaunchKind::Box, LaunchMotion::Middle) && !clicksIn(LaunchKind::Disc, LaunchMotion::Middle));
    assert(launchTimes(LaunchMotion::Open, LaunchMotion::Hole).ownEnd);
    assert(pickLaunchClose(LaunchClose::Random, 0) != pickLaunchClose(LaunchClose::Random, 1));
    assert(pickLaunchClose(static_cast<LaunchClose>(9), 0) == LaunchClose::Circle);
    assert(launchKindOf(RowShape::CaseBand) == LaunchKind::Box && launchKindOf(RowShape::Gba) == LaunchKind::Card);
    std::puts("launch motion ok");
}
