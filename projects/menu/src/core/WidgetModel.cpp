#include "WidgetStore.hpp"

#include <algorithm>
#include <bit>
#include <climits>
#include <cstdlib>
#include <cstdint>
#include <iterator>

namespace switchu::widgets {

const char* typeKey(WidgetType type) {
    switch (type) {
        case WidgetType::Clock: return "clock";
        case WidgetType::RecentlyPlayed: return "recently_played";
        case WidgetType::ImagePin: return "image_pin";
        case WidgetType::Batteries: return "batteries";
        case WidgetType::NowPlaying: return "now_playing";
        case WidgetType::Calendar: return "calendar";
        case WidgetType::SpotifyPlaylists: return "spotify_playlists";
        case WidgetType::Profile: return "profile";
        case WidgetType::RandomGame: return "random_game";
        case WidgetType::Storage: return "storage";
        case WidgetType::Note: return "note";
        case WidgetType::Countdown: return "countdown";
        case WidgetType::Pin: return "pin";
    }
    return "clock";
}

bool parseType(const std::string& value, WidgetType& type) {
    if (value == "recent_playtime") { // joined to the last game's widget
        type = WidgetType::RecentlyPlayed;
        return true;
    }
    for (const WidgetType candidate : kWidgetTypes) {
        if (value == typeKey(candidate)) {
            type = candidate;
            return true;
        }
    }
    return false;
}

int styleCount(WidgetType type) {
    switch (type) {
        case WidgetType::Clock: return 3;
        case WidgetType::NowPlaying: return 4;
        case WidgetType::RecentlyPlayed:
        case WidgetType::SpotifyPlaylists:
        case WidgetType::ImagePin: // a pinned playlist's: cover or record
            return 2;
        default: return 1;
    }
}

std::vector<WidgetSize> supportedSizes(WidgetType type, AppLayoutMode layout) {
    if (layout == AppLayoutMode::DynamicLine) {
        // One row: only the ones whose square says it all.
        switch (type) {
            case WidgetType::Clock:
            case WidgetType::NowPlaying:
            case WidgetType::SpotifyPlaylists:
            case WidgetType::ImagePin:
            case WidgetType::Pin:
            case WidgetType::RandomGame:
            case WidgetType::Storage:
            case WidgetType::Note:
            case WidgetType::Countdown:
                return {{1, 1}};
            default:
                return {};
        }
    }
    // The first is what a saved widget of no known size becomes.
    switch (type) {
        case WidgetType::Clock:
        case WidgetType::Note:
            return {{1, 1}, {2, 1}, {2, 2}};
        case WidgetType::RandomGame:
        case WidgetType::Storage:
        case WidgetType::Countdown:
            return {{1, 1}, {2, 1}};
        case WidgetType::RecentlyPlayed:
            return {{2, 1}, {2, 2}, {4, 2}};
        case WidgetType::ImagePin:
            return {std::begin(kGameTileSizes), std::end(kGameTileSizes)};
        case WidgetType::Pin:
            return {{1, 1}, {2, 1}, {1, 2}, {2, 2}, {3, 3}};
        case WidgetType::Batteries:
        case WidgetType::SpotifyPlaylists:
            return {{2, 1}, {1, 1}, {2, 2}};
        case WidgetType::NowPlaying:
            return {{2, 1}, {1, 1}, {2, 2}, {4, 2}};
        case WidgetType::Calendar:
            return {{2, 2}, {1, 1}, {2, 1}};
        case WidgetType::Profile:
            return {{2, 1}, {2, 2}};
    }
    return {{1, 1}};
}

int daysUntil(int date, int year, int month, int day) {
    // Days since a fixed day, counting years from March (leap day last).
    const auto serial = [](int y, int m, int d) {
        y -= m <= 2;
        const int era = y / 400, yoe = y - era * 400;
        const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
    };
    return serial(date / 10000, date / 100 % 100, date % 100) - serial(year, month, day);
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

std::vector<int> packTiles(const std::vector<WidgetSize>& sizes, int columns, int rows) {
    columns = std::max(1, columns);
    rows = std::max(1, rows);
    std::vector<int> cells;
    std::vector<bool> taken;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        const WidgetSize size{std::clamp(sizes[i].columns, 1, columns), std::clamp(sizes[i].rows, 1, rows)};
        int spot = freeSpot(taken, columns, rows, size, 0);
        if (spot < 0) {
            spot = static_cast<int>(taken.size());
            taken.resize(taken.size() + static_cast<std::size_t>(columns * rows), false);
            cells.resize(taken.size(), kFreeCell);
        }
        for (int y = 0; y < size.rows; ++y)
            for (int x = 0; x < size.columns; ++x) {
                const auto at = static_cast<std::size_t>(spot + y * columns + x);
                taken[at] = true;
                cells[at] = x == 0 && y == 0 ? static_cast<int>(i) : kCoveredCell;
            }
    }
    return cells;
}

namespace {

struct Tile {
    std::uint64_t id = 0;
    int from = 0;
    WidgetSize size;
    bool underneath = false; // has to give way
};

struct Seat {
    int cell = 0;
    int cost = 0;
    int page = 0; // index into SeatSearch::used
    std::uint64_t mask = 0;
};

std::uint64_t footprint(int local, WidgetSize size, int columns) {
    std::uint64_t mask = 0;
    for (int y = 0; y < size.rows; ++y)
        for (int x = 0; x < size.columns; ++x)
            mask |= std::uint64_t{1} << (local + y * columns + x);
    return mask;
}

bool insidePage(int local, WidgetSize size, int columns, int rows) {
    return local % columns + size.columns <= columns && local / columns + size.rows <= rows;
}

// Seats every tile without overlaps for the smallest total cost.
struct SeatSearch {
    std::uint64_t used[2] = {};          // cells taken: target page, page left
    std::vector<std::vector<Seat>> seats; // per tile, cheapest first
    std::vector<Seat> current, best;
    int bestCost = INT_MAX;
    // ponytail: past this the best seating so far stands, or the drop counts
    // as not fitting. Only crowded 8x5 pages get near it.
    int nodes = 20000;

    void search(std::size_t next, int cost) {
        if (next == seats.size()) {
            bestCost = cost; // the callers' check keeps it below the last one
            best = current;
            return;
        }
        for (const Seat& seat : seats[next]) {
            if (cost + seat.cost >= bestCost || --nodes < 0)
                return;
            if (used[seat.page] & seat.mask)
                continue;
            used[seat.page] |= seat.mask;
            current.push_back(seat);
            search(next + 1, cost + seat.cost);
            current.pop_back();
            used[seat.page] &= ~seat.mask;
        }
    }
};

} // namespace

int placeTile(std::vector<std::uint64_t>& slots, int columns, int rows,
              const std::function<WidgetSize(std::uint64_t)>& sizeOf,
              std::uint64_t held, int target,
              std::vector<std::pair<int, int>>& moves) {
    const int perPage = columns * rows;
    if (held == 0 || target < 0 || columns <= 0 || rows <= 0 || perPage > 64)
        return -1;
    const auto spanOf = [&](std::uint64_t id) {
        const WidgetSize size = sizeOf(id);
        return WidgetSize{std::clamp(size.columns, 1, columns), std::clamp(size.rows, 1, rows)};
    };
    const auto pageTiles = [&](int page) {
        std::vector<Tile> tiles;
        for (int cell = page * perPage;
             cell < std::min((page + 1) * perPage, static_cast<int>(slots.size())); ++cell)
            if (const auto id = slots[static_cast<std::size_t>(cell)]; id != 0 && id != held)
                tiles.push_back({id, cell, spanOf(id)});
        return tiles;
    };

    const WidgetSize size = spanOf(held);
    const auto source = std::find(slots.begin(), slots.end(), held);
    const int from = source == slots.end() ? -1 : static_cast<int>(source - slots.begin());
    const int page = target / perPage;
    const int fromPage = from < 0 ? page : from / perPage;
    const int column = target % perPage % columns, row = target % perPage / columns;

    // Where the ghost shows it first, then any other place that covers the cell.
    std::vector<int> anchors{std::min(row, rows - size.rows) * columns +
                             std::min(column, columns - size.columns)};
    for (int y = 0; y < size.rows; ++y)
        for (int x = 0; x < size.columns; ++x)
            if (const int local = (row - y) * columns + column - x;
                column >= x && row >= y && insidePage(local, size, columns, rows) &&
                local != anchors.front() && page * perPage + local != from)
                anchors.push_back(local);

    std::uint64_t leftPageUsed = 0;
    if (fromPage != page)
        for (const Tile& tile : pageTiles(fromPage))
            if (insidePage(tile.from % perPage, tile.size, columns, rows))
                leftPageUsed |= footprint(tile.from % perPage, tile.size, columns);

    for (const int anchor : anchors) {
        const std::uint64_t heldMask = footprint(anchor, size, columns);
        std::vector<Tile> tiles = pageTiles(page);
        std::uint64_t kept = heldMask;
        int underneath = 0;
        for (Tile& tile : tiles) {
            const int local = tile.from % perPage;
            // Also one that hangs off the page or overlaps another: it never gets lost.
            tile.underneath = !insidePage(local, tile.size, columns, rows) ||
                              (footprint(local, tile.size, columns) & kept) != 0;
            if (tile.underneath) ++underneath;
            else kept |= footprint(local, tile.size, columns);
        }
        // The big ones choose first; the small ones fit in what is left.
        std::stable_sort(tiles.begin(), tiles.end(), [](const Tile& a, const Tile& b) {
            return a.size.columns * a.size.rows > b.size.columns * b.size.rows;
        });

        // Each try frees more: the rest of the page, then the page left behind.
        for (int attempt = 0; attempt < (fromPage != page ? 4 : 2); ++attempt) {
            const bool shuffle = attempt % 2 != 0, otherPage = attempt >= 2;
            std::vector<Tile> moving;
            SeatSearch search;
            search.used[0] = shuffle ? heldMask : kept;
            search.used[1] = leftPageUsed;
            for (const Tile& tile : tiles) {
                if (!shuffle && !tile.underneath)
                    continue;
                moving.push_back(tile);
                auto& seats = search.seats.emplace_back();
                const int home = tile.from % perPage;
                for (int side = 0; side < (otherPage ? 2 : 1); ++side)
                    for (int local = 0; local < perPage; ++local) {
                        if (!insidePage(local, tile.size, columns, rows))
                            continue;
                        const std::uint64_t mask = footprint(local, tile.size, columns);
                        if (mask & (side == 0 ? heldMask : leftPageUsed))
                            continue;
                        // Sideways before up or down. On the page left behind,
                        // near the hole.
                        const int near = side == 0 ? home : from % perPage;
                        int cost = 2 * std::abs(local % columns - near % columns) +
                                   3 * std::abs(local / columns - near / columns);
                        const bool stays = side == 0 && local == home;
                        if (side == 1) cost += 1000;
                        else if (!tile.underneath && !stays) cost += 50;
                        // A same-size tile trades places on its own page.
                        if (side == 0 && from >= 0 && fromPage == page && underneath == 1 &&
                            tile.underneath && tile.size == size && local == from % perPage)
                            cost = 0;
                        seats.push_back({(side == 0 ? page : fromPage) * perPage + local,
                                         cost, side, mask});
                    }
                std::stable_sort(seats.begin(), seats.end(),
                    [](const Seat& a, const Seat& b) { return a.cost < b.cost; });
            }
            search.search(0, 0);
            if (search.bestCost == INT_MAX)
                continue;

            slots.resize(std::max(slots.size(),
                                  static_cast<std::size_t>((page + 1) * perPage)), 0);
            slots.resize(std::max(slots.size(),
                                  static_cast<std::size_t>((fromPage + 1) * perPage)), 0);
            if (from >= 0) slots[static_cast<std::size_t>(from)] = 0;
            for (const Tile& tile : moving) slots[static_cast<std::size_t>(tile.from)] = 0;
            for (std::size_t i = 0; i < moving.size(); ++i) {
                slots[static_cast<std::size_t>(search.best[i].cell)] = moving[i].id;
                if (search.best[i].cell != moving[i].from)
                    moves.emplace_back(moving[i].from, search.best[i].cell);
            }
            slots[static_cast<std::size_t>(page * perPage + anchor)] = held;
            return page * perPage + anchor;
        }
    }
    return -1;
}

int resizeTile(std::vector<std::uint64_t>& slots, int columns, int rows,
               const std::function<WidgetSize(std::uint64_t)>& sizeOf,
               std::uint64_t id, std::vector<std::pair<int, int>>& moves) {
    const auto found = std::find(slots.begin(), slots.end(), id);
    if (id == 0 || found == slots.end())
        return -1;
    const int from = static_cast<int>(found - slots.begin());
    if (const int cell = placeTile(slots, columns, rows, sizeOf, id, from, moves); cell >= 0)
        return cell;

    const int perPage = columns * rows, count = static_cast<int>(slots.size());
    slots[static_cast<std::size_t>(from)] = 0;
    std::vector<bool> taken(slots.size(), false);
    for (int cell = 0; cell < count; ++cell) {
        if (slots[static_cast<std::size_t>(cell)] == 0) continue;
        const auto size = sizeOf(slots[static_cast<std::size_t>(cell)]);
        for (int y = 0; y < size.rows; ++y)
            for (int x = 0; x < size.columns; ++x)
                if (const int at = cell + y * columns + x; at < count)
                    taken[static_cast<std::size_t>(at)] = true;
    }
    int cell = freeSpot(taken, columns, rows, sizeOf(id), (from / perPage + 1) * perPage % count);
    if (cell < 0) {
        cell = (count + perPage - 1) / perPage * perPage;
        slots.resize(static_cast<std::size_t>(cell + perPage), 0);
    }
    slots[static_cast<std::size_t>(cell)] = id;
    return cell;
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
        {{3, 2}, {2, 2}},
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

    if (type == WidgetType::ImagePin) // a game's sizes: down within their face
        return demoteGameTileToFit(preferred, cols, rows);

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
