#pragma once
// Medals from play time only: what the console already counts per user
// (pdm). Nothing is stored: a medal is earned while its count reaches the
// goal, so they never go out of step with the console.

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace switchu::medals {

enum class Tier : std::uint8_t { Bronze, Silver, Gold };
inline constexpr int tierPoints(Tier t) { return t == Tier::Gold ? 50 : t == Tier::Silver ? 25 : 10; }

enum class Counts : std::uint8_t { GameHours, TotalHours, GamesPlayed };

struct Medal {
    const char* key;      // i18n: medals.<key> (name), medals.<key>_desc
    const char* name;     // English fallbacks
    const char* about;
    Counts counts;
    std::uint32_t goal;   // hours or games
    Tier tier;
};

// Every game can earn these.
inline constexpr std::array<Medal, 5> kPerGame{{
    {"game_1h", "First steps", "Play it for 1 hour", Counts::GameHours, 1, Tier::Bronze},
    {"game_10h", "Hooked", "Play it for 10 hours", Counts::GameHours, 10, Tier::Bronze},
    {"game_25h", "Committed", "Play it for 25 hours", Counts::GameHours, 25, Tier::Silver},
    {"game_50h", "Devoted", "Play it for 50 hours", Counts::GameHours, 50, Tier::Silver},
    {"game_100h", "Legend", "Play it for 100 hours", Counts::GameHours, 100, Tier::Gold},
}};

// Earned once, across every game.
inline constexpr std::array<Medal, 7> kOverall{{
    {"total_10h", "Getting started", "Play for 10 hours in all", Counts::TotalHours, 10, Tier::Bronze},
    {"total_100h", "Marathon", "Play for 100 hours in all", Counts::TotalHours, 100, Tier::Silver},
    {"total_500h", "Tireless", "Play for 500 hours in all", Counts::TotalHours, 500, Tier::Gold},
    {"total_1000h", "Unstoppable", "Play for 1,000 hours in all", Counts::TotalHours, 1000, Tier::Gold},
    {"games_5", "Curious", "Play 5 different games", Counts::GamesPlayed, 5, Tier::Bronze},
    {"games_25", "Explorer", "Play 25 different games", Counts::GamesPlayed, 25, Tier::Silver},
    {"games_50", "Collector", "Play 50 different games", Counts::GamesPlayed, 50, Tier::Gold},
}};

struct GameTime {
    std::uint64_t titleId = 0;
    std::uint64_t seconds = 0;
};

inline std::uint64_t hours(std::uint64_t seconds) { return seconds / 3600; }

struct Summary {
    std::vector<GameTime> games;  // played (some time), most played first
    std::uint64_t totalSeconds = 0;
    std::array<int, 3> medals{};  // earned, by Tier
    int points = 0;

    int level() const { return 1 + points / 100; }
    // The count a medal looks at.
    std::uint64_t progress(const Medal& m, std::uint64_t gameSeconds = 0) const {
        switch (m.counts) {
            case Counts::GameHours: return hours(gameSeconds);
            case Counts::TotalHours: return hours(totalSeconds);
            case Counts::GamesPlayed: return games.size();
        }
        return 0;
    }
};

inline Summary summarize(std::vector<GameTime> games) {
    Summary s;
    std::erase_if(games, [](const GameTime& g) { return g.seconds == 0; });
    std::sort(games.begin(), games.end(),
              [](const GameTime& a, const GameTime& b) { return a.seconds > b.seconds; });
    s.games = std::move(games);
    for (const auto& g : s.games) s.totalSeconds += g.seconds;
    const auto earn = [&s](const Medal& m, std::uint64_t gameSeconds) {
        if (s.progress(m, gameSeconds) < m.goal) return;
        ++s.medals[static_cast<int>(m.tier)];
        s.points += tierPoints(m.tier);
    };
    for (const auto& m : kOverall) earn(m, 0);
    for (const auto& g : s.games)
        for (const auto& m : kPerGame) earn(m, g.seconds);
    return s;
}

// The overall one nearest to being earned. None left: null.
struct Next {
    const Medal* medal = nullptr;
    float progress = 1.f; // 0-1
};
inline Next nextMedal(const Summary& summary) {
    Next next;
    float best = -1.f;
    for (const auto& medal : kOverall) {
        const float progress = static_cast<float>(summary.progress(medal)) / static_cast<float>(medal.goal);
        if (progress < 1.f && progress > best) {
            best = progress;
            next = {&medal, progress};
        }
    }
    return next;
}

} // namespace switchu::medals
