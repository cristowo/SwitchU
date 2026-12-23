#include "steamgriddb/BulkPlan.hpp"

#include <algorithm>
#include <cassert>

using namespace steamgriddb;
using K = ArtworkKind;

static bool gets(const TitlePlan& p, K kind) {
    return std::count(p.get.begin(), p.get.end(), kind) == 1;
}

int main() {
    const ScrapeKinds none{.wide = false, .posters = false, .heroes = false, .logos = false};
    ScrapeKinds squares = none;
    squares.square = true;
    // A bare game gets it and shows it.
    TitlePlan p = planTitle(squares, {});
    assert(p.get.size() == 1 && gets(p, K::GridSquare) && p.squareFace == K::GridSquare);
    // One arranged by hand is left alone: a cover, another kind of cover, its own icon.
    for (const TitleArt& has : {TitleArt{.square = true}, TitleArt{.icon = true},
                                TitleArt{.choseOwnIcon = true}}) {
        p = planTitle(squares, has);
        assert(p.get.empty() && p.squareFace == K::None);
    }
    // "Also those": what is there isn't downloaded again, the other kind is.
    ScrapeKinds all = squares;
    all.all = true;
    p = planTitle(all, {.square = true});
    assert(p.get.empty() && p.squareFace == K::GridSquare);
    p = planTitle(all, {.icon = true});
    assert(p.get.size() == 1 && gets(p, K::GridSquare));
    // Both ticked: both come, the cover is the one shown.
    all.icon = true;
    p = planTitle(all, {});
    assert(p.get.size() == 2 && gets(p, K::Icon) && p.squareFace == K::GridSquare);
    all.square = false;
    assert(planTitle(all, {}).squareFace == K::Icon);

    // Background with the logo on wide tiles: both files, once, and HOME's
    // background stays as it was unless that was asked for too.
    ScrapeKinds wide = none;
    wide.heroTile = true;
    p = planTitle(wide, {});
    assert(p.get.size() == 2 && gets(p, K::Hero) && gets(p, K::Logo) && p.heroOnlyForTile);
    assert(!planTitle(wide, {.hero = true}).heroOnlyForTile); // it already was the background
    wide.heroes = wide.logos = true;
    p = planTitle(wide, {});
    assert(p.get.size() == 2 && !p.heroOnlyForTile);
    // A hero kept for the background doesn't count as a wide cover.
    wide = none;
    wide.wide = true;
    p = planTitle(wide, {.hero = true, .logo = true});
    assert(p.get.size() == 1 && gets(p, K::GridWide) && p.wideFace == K::GridWide);
    wide.heroTile = true;
    p = planTitle(wide, {});
    assert(p.get.size() == 3 && p.wideFace == K::GridWide);

    // Nothing asked for, nothing done; everything there, nothing to get.
    assert(!none.any());
    p = planTitle({true, true, true, true, true, true, true, true},
                  {.square = true, .icon = true, .wide = true, .poster = true,
                   .hero = true, .logo = true});
    assert(p.get.empty());
    return 0;
}
