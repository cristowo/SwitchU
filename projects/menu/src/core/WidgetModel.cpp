#include "WidgetStore.hpp"

#include <algorithm>
#include <bit>
#include <climits>
#include <cstdint>

namespace switchu::widgets {

const char* typeKey(WidgetType type) {
    switch (type) {
        case WidgetType::Clock: return "clock";
        case WidgetType::RecentlyPlayed: return "recently_played";
        case WidgetType::RecentPlaytime: return "recent_playtime";
        case WidgetType::RandomScreenshot: return "random_screenshot";
        case WidgetType::ImagePin: return "image_pin";
        case WidgetType::Batteries: return "batteries";
        case WidgetType::NowPlaying: return "now_playing";
        case WidgetType::Calendar: return "calendar";
        case WidgetType::SpotifyPlaylists: return "spotify_playlists";
    }
    return "clock";
}

const char* fallbackName(WidgetType type) {
    switch (type) {
        case WidgetType::Clock: return "Clock";
        case WidgetType::RecentlyPlayed: return "Recently played";
        case WidgetType::RecentPlaytime: return "Recent playtime";
        case WidgetType::RandomScreenshot: return "Random screenshot";
        case WidgetType::ImagePin: return "Image pin";
        case WidgetType::Batteries: return "Batteries";
        case WidgetType::NowPlaying: return "Now playing";
        case WidgetType::Calendar: return "Calendar";
        case WidgetType::SpotifyPlaylists: return "Spotify playlists";
    }
    return "Widget";
}

bool parseType(const std::string& value, WidgetType& type) {
    for (WidgetType candidate : {WidgetType::Clock, WidgetType::RecentlyPlayed,
                                 WidgetType::RecentPlaytime, WidgetType::RandomScreenshot,
                                 WidgetType::ImagePin, WidgetType::Batteries,
                                 WidgetType::NowPlaying, WidgetType::Calendar,
                                 WidgetType::SpotifyPlaylists}) {
        if (value == typeKey(candidate)) {
            type = candidate;
            return true;
        }
    }
    return false;
}

std::vector<WidgetSize> supportedSizes(WidgetType type, AppLayoutMode layout) {
    if (layout == AppLayoutMode::DynamicLine) {
        if (type == WidgetType::RecentlyPlayed || type == WidgetType::RecentPlaytime ||
            type == WidgetType::RandomScreenshot || type == WidgetType::Batteries ||
            type == WidgetType::NowPlaying || type == WidgetType::Calendar ||
            type == WidgetType::SpotifyPlaylists)
            return {};
        return {{1, 1}};
    }
    switch (type) {
        case WidgetType::Clock:
            return {{1, 1}, {2, 1}};
        case WidgetType::RecentlyPlayed:
            // The user-facing 1x2 card is one row high and two columns wide.
            return {{2, 1}};
        case WidgetType::RecentPlaytime:
            return {{2, 1}};
        case WidgetType::RandomScreenshot:
            return {};
        case WidgetType::ImagePin:
            return {{1, 1}, {2, 1}, {1, 2}, {2, 2}};
        case WidgetType::Batteries:
            return {{2, 1}, {2, 2}};
        case WidgetType::NowPlaying:
            // 2x1 first: what a saved widget of no known size becomes.
            return {{2, 1}, {1, 1}, {2, 2}};
        case WidgetType::SpotifyPlaylists:
            return {{2, 1}};
        case WidgetType::Calendar:
            return {{2, 2}, {1, 1}};
    }
    return {{1, 1}};
}

WidgetSize validatedSize(WidgetType type, WidgetSize requested, AppLayoutMode layout) {
    const auto sizes = supportedSizes(type, layout);
    if (sizes.empty()) return {0, 0};
    const auto found = std::find(sizes.begin(), sizes.end(), requested);
    return found == sizes.end() ? sizes.front() : *found;
}

int calendarDaysInMonth(int year, int month) {
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : kDays[std::clamp(month, 1, 12) - 1];
}

int calendarLeadingBlanks(int monthDay, int weekday, int firstWeekday) {
    const int weekdayOfFirst = ((weekday - (monthDay - 1)) % 7 + 7) % 7;
    return (weekdayOfFirst - firstWeekday + 7) % 7;
}

int freeSpot(const std::vector<bool>& taken, int columns, int rows, WidgetSize size, int from) {
    const int count = static_cast<int>(taken.size()), perPage = columns * rows;
    const auto fits = [&](int index) {
        const int cell = index % perPage;
        if (cell % columns + size.columns > columns || cell / columns + size.rows > rows)
            return false;
        for (int y = 0; y < size.rows; ++y)
            for (int x = 0; x < size.columns; ++x) {
                const int at = index + y * columns + x;
                if (at >= count || taken[static_cast<std::size_t>(at)]) return false;
            }
        return true;
    };
    for (int n = 0; n < count; ++n)
        if (const int index = (from + n) % count; fits(index)) return index;
    return -1;
}

namespace {

struct FillSearch {
    int columns = 0;
    int rows = 0;
    int cells = 0;
    const std::vector<PageFillItem>* items = nullptr;
    std::vector<WidgetSize> gameSizes;   // largest first
    std::uint64_t used = 0;              // cells taken or left empty
    std::vector<PageFillSpot> current;
    std::vector<PageFillSpot> best;
    bool found = false;
    int bestEmpty = INT_MAX;
    int bestKinds = 0;
    int bestRank = 0;
    long bestOrder = 0;
    long nodes = 0;
    // ponytail: the search stops here; on 8x5 grids with few tiles the answer
    // is the best seen so far. Raise it, or prune by area, if that shows.
    static constexpr long kMaxNodes = 120000;

    bool fits(int cell, WidgetSize size) const {
        const int column = cell % columns;
        const int row = cell / columns;
        if (column + size.columns > columns || row + size.rows > rows)
            return false;
        for (int dy = 0; dy < size.rows; ++dy)
            for (int dx = 0; dx < size.columns; ++dx)
                if ((used >> (cell + dy * columns + dx)) & 1u)
                    return false;
        return true;
    }

    void toggle(int cell, WidgetSize size) {
        for (int dy = 0; dy < size.rows; ++dy)
            for (int dx = 0; dx < size.columns; ++dx)
                used ^= std::uint64_t{1} << (cell + dy * columns + dx);
    }

    static int priorityRank(WidgetSize size) {
        int rank = 0;
        for (const auto& wanted : kPageFillPriority) {
            if (wanted == size)
                return rank;
            ++rank;
        }
        return rank;
    }

    void score(int empty) {
        std::vector<WidgetSize> kinds;
        int rank = 0;
        long order = 0;
        const long count = static_cast<long>(current.size());
        for (long i = 0; i < count; ++i) {
            const auto& spot = current[static_cast<std::size_t>(i)];
            if (!(*items)[static_cast<std::size_t>(i)].resizable)
                continue;
            if (std::find(kinds.begin(), kinds.end(), spot.size) == kinds.end())
                kinds.push_back(spot.size);
            rank += priorityRank(spot.size);
            order += static_cast<long>(spot.size.columns * spot.size.rows) * (count - i);
        }
        const int kindCount = static_cast<int>(kinds.size());
        bool better = !found || empty < bestEmpty;
        if (found && empty == bestEmpty) {
            if (kindCount != bestKinds) better = kindCount > bestKinds;
            else if (rank != bestRank) better = rank < bestRank;
            else better = order > bestOrder;
        }
        if (!better)
            return;
        found = true;
        best = current;
        bestEmpty = empty;
        bestKinds = kindCount;
        bestRank = rank;
        bestOrder = order;
    }

    void search(int cell, std::size_t next, int empty) {
        if (++nodes > kMaxNodes || empty > bestEmpty)
            return;
        while (cell < cells && ((used >> cell) & 1u))
            ++cell;
        const int free = cells - std::popcount(used);
        if (next == items->size()) {
            score(empty + free);
            return;
        }
        if (cell >= cells || static_cast<int>(items->size() - next) > free)
            return;
        const PageFillItem& item = (*items)[next];
        const std::vector<WidgetSize> fixed{item.size};
        for (const WidgetSize size : item.resizable ? gameSizes : fixed) {
            if (!fits(cell, size))
                continue;
            toggle(cell, size);
            current.push_back({cell, size});
            search(cell + 1, next + 1, empty);
            current.pop_back();
            toggle(cell, size);
        }
        // Or this cell stays empty (a fixed tile may not fit otherwise).
        toggle(cell, {1, 1});
        search(cell + 1, next, empty + 1);
        toggle(cell, {1, 1});
    }
};

} // namespace

std::vector<PageFillSpot> planPageFill(int columns, int rows,
                                       const std::vector<PageFillItem>& items,
                                       const std::vector<WidgetSize>& gameSizes) {
    FillSearch search;
    search.columns = columns;
    search.rows = rows;
    search.cells = columns * rows;
    if (items.empty() || search.cells <= 0 || search.cells > 64 ||
        static_cast<int>(items.size()) > search.cells)
        return {};
    search.items = &items;
    search.gameSizes = gameSizes;
    std::stable_sort(search.gameSizes.begin(), search.gameSizes.end(),
                     [](WidgetSize a, WidgetSize b) {
                         return a.columns * a.rows > b.columns * b.rows;
                     });
    search.search(0, 0, 0);
    return search.found ? search.best : std::vector<PageFillSpot>{};
}

std::vector<WidgetSize> gameTileDemotionChain(WidgetSize preferred) {
    preferred.columns = std::max(1, preferred.columns);
    preferred.rows = std::max(1, preferred.rows);
    // Legacy 3×2 → 2×2 so saved layouts keep a multi-cell tile without wide art.
    if (preferred.columns == 3 && preferred.rows == 2)
        preferred = {2, 2};

    // The fork's extra sizes step down within their face first (a hero stays a
    // hero, a poster a poster), then join PoloNX's ladder.
    const bool knownGame = isGameTileSize(preferred.columns, preferred.rows) &&
        !(preferred.columns == 1 && preferred.rows == 2);

    std::vector<WidgetSize> chain;
    auto pushUnique = [&](WidgetSize size) {
        if (chain.empty() || !(chain.back() == size))
            chain.push_back(size);
    };

    pushUnique(preferred);
    // One step down to the face's PoloNX size, whose ladder follows.
    static constexpr WidgetSize kStepDown[][2] = {
        {{5, 2}, {4, 2}}, {{3, 4}, {2, 3}}, {{3, 3}, {2, 2}}, {{3, 1}, {2, 1}},
    };
    for (const auto& step : kStepDown) {
        if (preferred == step[0]) {
            preferred = step[1];
            pushUnique(preferred);
            break;
        }
    }
    if (knownGame) {
        if (preferred.columns == 4 && preferred.rows == 2) {
            pushUnique({2, 2});
            pushUnique({2, 1});
        } else if (preferred.columns == 2 && preferred.rows == 3) {
            pushUnique({2, 2});
            pushUnique({2, 1});
        } else if (preferred.columns == 2 && preferred.rows == 2) {
            pushUnique({2, 1});
        }
    } else {
        // Non-game spans (e.g. widget 1×2): shrink the oversized axis next.
        if (preferred.columns > 1 && preferred.rows > 1)
            pushUnique({std::max(1, preferred.columns / 2),
                        std::max(1, preferred.rows / 2)});
        if (preferred.columns > 1)
            pushUnique({1, preferred.rows});
        if (preferred.rows > 1)
            pushUnique({preferred.columns, 1});
    }
    pushUnique({1, 1});
    return chain;
}

WidgetSize demoteGameTileToFit(WidgetSize preferred, int gridColumns, int gridRows) {
    const int cols = std::max(1, gridColumns);
    const int rows = std::max(1, gridRows);
    for (const WidgetSize candidate : gameTileDemotionChain(preferred)) {
        if (candidate.columns <= cols && candidate.rows <= rows)
            return candidate;
    }
    return {1, 1};
}

WidgetSize demoteWidgetTileToFit(WidgetType type, WidgetSize requested,
                                 AppLayoutMode layout,
                                 int gridColumns, int gridRows) {
    const int cols = std::max(1, gridColumns);
    const int rows = std::max(1, gridRows);
    const WidgetSize preferred = validatedSize(type, requested, layout);
    if (preferred.columns == 0 || preferred.rows == 0)
        return preferred;
    if (preferred.columns <= cols && preferred.rows <= rows)
        return preferred;

    auto sizes = supportedSizes(type, layout);
    std::sort(sizes.begin(), sizes.end(), [](const WidgetSize& a, const WidgetSize& b) {
        const int areaA = a.columns * a.rows;
        const int areaB = b.columns * b.rows;
        if (areaA != areaB)
            return areaA > areaB;
        if (a.columns != b.columns)
            return a.columns > b.columns;
        return a.rows > b.rows;
    });
    // Prefer a shrink of the requested face (no axis growth) before a reshape.
    for (const WidgetSize candidate : sizes) {
        if (candidate.columns <= cols && candidate.rows <= rows &&
            candidate.columns <= preferred.columns &&
            candidate.rows <= preferred.rows)
            return candidate;
    }
    for (const WidgetSize candidate : sizes) {
        if (candidate.columns <= cols && candidate.rows <= rows)
            return candidate;
    }
    return {1, 1};
}

} // namespace switchu::widgets
