#pragma once
#include "core/AppLayoutMode.hpp"
#include <algorithm>
#include <cstdint>
#include <span>

// How a game shown in a shell leaves HOME as it starts. No drawing here
// (LaunchAnimation does it): what there is to choose from, and when each thing
// happens. Saved in the config as its number: a new one goes last.
enum class LaunchMotion : std::uint8_t {
    Random,
    Fall,   // to the middle, two turns, and down off the screen
    Click,  // one turn, then up, and a cartridge clicks in
    Middle, // the same without the turn; a box comes closer; a disc spins
    Open,   // the box opens, and what it has inside leaves as its own kind does
    Enter,  // it opens, and in we go
    Roll,   // the disc drops and rolls away
    Hole,   // through its hole
};
enum class LaunchClose : std::uint8_t { Random, Circle, Fade };
enum class BoxInside : std::uint8_t { Disc = 1, Cartridge }; // (saved in the config too)

// Each kind of shell has its own list (and its place in the config).
enum class LaunchKind : std::uint8_t { Card, Box, Disc };
constexpr int kLaunchKinds = 3;
constexpr LaunchKind launchKindOf(RowShape shell) {
    return isGameBox(shell) ? LaunchKind::Box : shell == RowShape::Disc ? LaunchKind::Disc : LaunchKind::Card;
}
constexpr LaunchMotion kCardMotions[] = {LaunchMotion::Fall, LaunchMotion::Click, LaunchMotion::Middle, LaunchMotion::Random};
constexpr LaunchMotion kBoxMotions[] = {LaunchMotion::Open, LaunchMotion::Fall, LaunchMotion::Enter, LaunchMotion::Middle,
                                        LaunchMotion::Random};
constexpr LaunchMotion kDiscMotions[] = {LaunchMotion::Fall, LaunchMotion::Roll, LaunchMotion::Hole, LaunchMotion::Middle,
                                         LaunchMotion::Random};
constexpr std::span<const LaunchMotion> launchMotionsOf(LaunchKind kind) {
    if (kind == LaunchKind::Box) return kBoxMotions;
    if (kind == LaunchKind::Disc) return kDiscMotions;
    return kCardMotions;
}
constexpr LaunchClose kLaunchCloses[] = {LaunchClose::Circle, LaunchClose::Fade, LaunchClose::Random};

constexpr LaunchKind launchKindOf(BoxInside inside) {
    return inside == BoxInside::Disc ? LaunchKind::Disc : LaunchKind::Card;
}
constexpr bool opensBox(LaunchMotion motion) { return motion == LaunchMotion::Open || motion == LaunchMotion::Enter; }
constexpr bool clicksIn(LaunchKind kind, LaunchMotion motion) {
    return kind == LaunchKind::Card && (motion == LaunchMotion::Click || motion == LaunchMotion::Middle);
}

// The one it does this time. `dice`: any number.
inline LaunchMotion pickLaunchMotion(LaunchKind kind, LaunchMotion chosen, std::uint64_t dice) {
    const auto all = launchMotionsOf(kind); // (Random is the last one)
    if (std::find(all.begin(), all.end(), chosen) == all.end()) return all.front();
    return chosen == LaunchMotion::Random ? all[dice % (all.size() - 1)] : chosen;
}
constexpr LaunchClose pickLaunchClose(LaunchClose chosen, std::uint64_t dice) {
    if (chosen == LaunchClose::Random) return dice % 2 == 0 ? LaunchClose::Circle : LaunchClose::Fade;
    return chosen == LaunchClose::Fade ? chosen : LaunchClose::Circle;
}

// In seconds. The screen closes around the game (from, to), holds, and shuts
// (from, to): all black before the end. `ownEnd`: the motion covers it itself.
struct LaunchTimes {
    float total;
    float click; // a cartridge is in; below 0, never
    float close[4];
    bool ownEnd = false;
};
constexpr float kBoxOpened = 0.62f; // from here on, what comes out has its own times
constexpr LaunchTimes launchTimes(LaunchMotion motion, LaunchMotion out = LaunchMotion::Fall) {
    switch (motion) {
    case LaunchMotion::Fall:   return {1.65f, -1.f, {0.45f, 1.00f, 1.38f, 1.60f}};
    case LaunchMotion::Click:  return {1.75f, 1.06f, {1.00f, 1.32f, 1.46f, 1.68f}};
    case LaunchMotion::Open: {
        LaunchTimes t = launchTimes(out);
        t.total += kBoxOpened;
        if (t.click >= 0.f) t.click += kBoxOpened;
        for (float& at : t.close) at += kBoxOpened;
        return t;
    }
    case LaunchMotion::Enter:  return {1.40f, -1.f, {0.f, 0.f, 1.20f, 1.34f}, true};
    case LaunchMotion::Roll:   return {1.60f, -1.f, {0.60f, 1.10f, 1.36f, 1.56f}};
    case LaunchMotion::Hole:   return {1.35f, -1.f, {0.f, 0.f, 1.16f, 1.28f}, true};
    default:                   return {1.45f, 0.76f, {0.70f, 1.02f, 1.16f, 1.38f}};
    }
}
