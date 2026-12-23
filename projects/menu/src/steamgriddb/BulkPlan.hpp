#pragma once
// What the "covers for every game" download does with one game. Pure, so the
// host test (tests/bulk_plan_test.cpp) covers it.

#include <vector>

namespace steamgriddb {

enum class ArtworkKind { None, Hero, Logo, Icon, Poster, GridWide, GridSquare };

// What the player asked for. With both covers of a tile shape, the tiles show
// the first and the other is there to change to.
struct ScrapeKinds {
    bool square = false, icon = false;  // 1x1 and 2x2 tiles
    bool wide = true, heroTile = false; // 2x1 and 4x2 (heroTile: background + logo)
    bool posters = true;
    bool heroes = true; // HOME's background
    bool logos = true;
    bool all = false;   // also the games that already have a cover of that shape

    bool any() const {
        return square || icon || wide || heroTile || posters || heroes || logos;
    }
};

// The files a game has, and what the player chose for it by hand.
struct TitleArt {
    bool square = false, icon = false, wide = false, poster = false;
    bool hero = false, logo = false;
    bool choseOwnIcon = false, choseHeroTile = false;
};

struct TitlePlan {
    std::vector<ArtworkKind> get; // missing files; what is there is never replaced
    ArtworkKind squareFace = ArtworkKind::None; // to show from now on (None: as it is)
    ArtworkKind wideFace = ArtworkKind::None;
    bool heroOnlyForTile = false; // it must not become HOME's background as well
};

inline TitlePlan planTitle(const ScrapeKinds& kinds, const TitleArt& has) {
    TitlePlan plan;
    const auto want = [&plan](ArtworkKind kind, bool present) {
        if (!present) plan.get.push_back(kind);
    };
    if ((kinds.square || kinds.icon)
        && (kinds.all || !(has.square || has.icon || has.choseOwnIcon))) {
        plan.squareFace = kinds.square ? ArtworkKind::GridSquare : ArtworkKind::Icon;
        if (kinds.square) want(ArtworkKind::GridSquare, has.square);
        if (kinds.icon) want(ArtworkKind::Icon, has.icon);
    }
    bool hero = kinds.heroes, logo = kinds.logos;
    if ((kinds.wide || kinds.heroTile) && (kinds.all || !(has.wide || has.choseHeroTile))) {
        plan.wideFace = kinds.wide ? ArtworkKind::GridWide : ArtworkKind::Hero;
        if (kinds.wide) want(ArtworkKind::GridWide, has.wide);
        if (kinds.heroTile) {
            hero = logo = true;
            plan.heroOnlyForTile = !kinds.heroes && !has.hero;
        }
    }
    if (kinds.posters) want(ArtworkKind::Poster, has.poster);
    if (hero) want(ArtworkKind::Hero, has.hero);
    if (logo) want(ArtworkKind::Logo, has.logo);
    return plan;
}

} // namespace steamgriddb
