#include "core/WidgetStore.hpp"

#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

using switchu::widgets::WidgetSize;
using switchu::widgets::WidgetType;

int main() {
    using switchu::widgets::supportedSizes;
    for (const WidgetType type : switchu::widgets::kWidgetTypes) {
        // Its name in the file comes back as itself, and its sizes are ones
        // the page can place.
        WidgetType parsedType{};
        assert(switchu::widgets::parseType(switchu::widgets::typeKey(type), parsedType));
        assert(parsedType == type);
        assert(switchu::widgets::styleCount(type) >= 1);
        for (const auto size : supportedSizes(type, AppLayoutMode::Grid))
            assert(switchu::widgets::isGameTileSize(size.columns, size.rows));
        const auto singleRow = supportedSizes(type, AppLayoutMode::DynamicLine);
        // The ones that were never on the row must not turn up there.
        const bool onRow = type != WidgetType::RecentlyPlayed && type != WidgetType::Batteries &&
            type != WidgetType::Calendar && type != WidgetType::Profile;
        assert((singleRow == (onRow ? std::vector<WidgetSize>{{1, 1}}
                                    : std::vector<WidgetSize>{})));
        assert((switchu::widgets::validatedSize(type, {2, 1}, AppLayoutMode::DynamicLine) ==
                (onRow ? WidgetSize{1, 1} : WidgetSize{0, 0})));
    }
    // A widget from before this version keeps its size.
    const std::pair<WidgetType, std::vector<WidgetSize>> before[] = {
        {WidgetType::Clock, {{1, 1}, {2, 1}}},
        {WidgetType::RecentlyPlayed, {{2, 1}}},
        {WidgetType::ImagePin, {{1, 1}, {2, 1}, {1, 2}, {2, 2}}},
        {WidgetType::Batteries, {{2, 1}, {2, 2}}},
        {WidgetType::NowPlaying, {{2, 1}, {1, 1}, {2, 2}}},
        {WidgetType::Calendar, {{2, 2}, {1, 1}}},
        {WidgetType::SpotifyPlaylists, {{2, 1}}},
    };
    for (const auto& [type, sizesBefore] : before)
        for (const auto size : sizesBefore)
            assert(switchu::widgets::validatedSize(type, size, AppLayoutMode::Grid) == size);
    WidgetType joined = WidgetType::Clock;
    assert(switchu::widgets::parseType("recent_playtime", joined));
    assert(joined == WidgetType::RecentlyPlayed);
    assert(!parseType("frog", joined)); // gone: a saved one is dropped as it is read
    assert(!switchu::widgets::parseType("random_screenshot", joined));

    using switchu::widgets::daysUntil;
    assert(daysUntil(20261225, 2026, 12, 24) == 1);
    assert(daysUntil(20261224, 2026, 12, 24) == 0);
    assert(daysUntil(20261201, 2026, 12, 24) == -23);
    assert(daysUntil(20270101, 2026, 12, 24) == 8);
    assert(daysUntil(20280301, 2028, 2, 28) == 2);   // a leap year
    assert(daysUntil(20270301, 2027, 2, 28) == 1);
    assert(daysUntil(20271224, 2026, 12, 24) == 365);

    assert((switchu::widgets::validatedSize(
                WidgetType::Clock, {4, 2}, AppLayoutMode::Grid) == WidgetSize{1, 1}));
    assert((switchu::widgets::validatedSize(
                WidgetType::ImagePin, {1, 2}, AppLayoutMode::Grid) == WidgetSize{1, 2}));

    assert((switchu::widgets::validatedSize(
                WidgetType::Calendar, {4, 2}, AppLayoutMode::Grid) == WidgetSize{2, 2}));
    WidgetType parsedCalendar = WidgetType::Clock;
    assert(switchu::widgets::parseType(
        switchu::widgets::typeKey(WidgetType::Calendar), parsedCalendar));
    assert(parsedCalendar == WidgetType::Calendar);
    assert(switchu::widgets::calendarDaysInMonth(2028, 2) == 29);
    assert(switchu::widgets::calendarDaysInMonth(2100, 2) == 28);
    assert(switchu::widgets::calendarDaysInMonth(2000, 2) == 29);
    assert(switchu::widgets::calendarDaysInMonth(2026, 11) == 30);
    // 2 Nov 2026 is a Monday, so the 1st is a Sunday.
    assert(switchu::widgets::calendarLeadingBlanks(2, 1, 0) == 0);
    assert(switchu::widgets::calendarLeadingBlanks(2, 1, 1) == 6);
    // 31 Jan 2026 is a Saturday, so the 1st is a Thursday.
    assert(switchu::widgets::calendarLeadingBlanks(31, 6, 0) == 4);
    assert(switchu::widgets::calendarLeadingBlanks(31, 6, 1) == 3);
    // Room for a new tile: 3x2 pages, the first one full but for its last cell.
    const std::vector<bool> taken{1, 1, 1, 1, 1, 0,  1, 0, 0, 0, 0, 0};
    assert(switchu::widgets::freeSpot(taken, 3, 2, {1, 1}, 0) == 5);
    assert(switchu::widgets::freeSpot(taken, 3, 2, {1, 1}, 6) == 7);
    assert(switchu::widgets::freeSpot(taken, 3, 2, {2, 2}, 0) == 7); // not across pages
    assert(switchu::widgets::freeSpot(taken, 3, 2, {2, 1}, 11) == 7); // round to the start
    assert(switchu::widgets::freeSpot(taken, 3, 2, {3, 2}, 0) == -1);
    assert(switchu::widgets::freeSpot({}, 3, 2, {1, 1}, 0) == -1);
    // Demote-to-fit keeps preferred size in storage; session span shrinks only.
    assert((switchu::widgets::demoteGameTileToFit({4, 2}, 5, 3) == WidgetSize{4, 2}));
    assert((switchu::widgets::demoteGameTileToFit({4, 2}, 3, 5) == WidgetSize{2, 2}));
    assert((switchu::widgets::demoteGameTileToFit({2, 3}, 3, 5) == WidgetSize{2, 3}));
    assert((switchu::widgets::demoteGameTileToFit({2, 3}, 3, 2) == WidgetSize{2, 2}));
    assert((switchu::widgets::demoteGameTileToFit({2, 3}, 1, 1) == WidgetSize{1, 1}));
    assert((switchu::widgets::demoteGameTileToFit({2, 1}, 1, 5) == WidgetSize{1, 1}));
    // The fork's sizes keep their face while they can.
    assert((switchu::widgets::demoteGameTileToFit({5, 2}, 4, 5) == WidgetSize{4, 2}));
    assert((switchu::widgets::demoteGameTileToFit({5, 2}, 3, 5) == WidgetSize{2, 2}));
    assert((switchu::widgets::demoteGameTileToFit({3, 4}, 3, 3) == WidgetSize{2, 3}));
    assert((switchu::widgets::demoteGameTileToFit({3, 3}, 2, 5) == WidgetSize{2, 2}));
    assert(switchu::widgets::isLandscapeWideGameTile(3, 2));
    assert((switchu::widgets::demoteGameTileToFit({3, 2}, 5, 3) == WidgetSize{3, 2}));
    assert((switchu::widgets::demoteGameTileToFit({3, 2}, 2, 5) == WidgetSize{2, 2}));
    assert((switchu::widgets::demoteGameTileToFit({3, 2}, 5, 1) == WidgetSize{2, 1}));
    assert((switchu::widgets::demoteGameTileToFit({3, 1}, 2, 1) == WidgetSize{2, 1}));
    assert((switchu::widgets::demoteGameTileToFit({1, 2}, 4, 1) == WidgetSize{1, 1}));
    assert((switchu::widgets::demoteWidgetTileToFit(
                WidgetType::Batteries, {2, 2}, AppLayoutMode::Grid, 3, 5) ==
            WidgetSize{2, 2}));
    assert((switchu::widgets::demoteWidgetTileToFit(
                WidgetType::Batteries, {2, 2}, AppLayoutMode::Grid, 2, 1) ==
            WidgetSize{2, 1}));
    assert((switchu::widgets::demoteWidgetTileToFit(
                WidgetType::ImagePin, {1, 2}, AppLayoutMode::Grid, 3, 1) ==
            WidgetSize{1, 1}));
    assert((switchu::widgets::demoteWidgetTileToFit(
                WidgetType::ImagePin, {3, 4}, AppLayoutMode::Grid, 5, 3) ==
            WidgetSize{2, 3})); // a tall photo stays tall
    assert((switchu::widgets::demoteWidgetTileToFit(
                WidgetType::NowPlaying, {4, 2}, AppLayoutMode::Grid, 3, 5) ==
            WidgetSize{2, 2}));

    for (const std::uint32_t id : {1u, 42u, 0xFFFFFFFFu}) {
        const auto titleId = switchu::widgets::widgetTitleId(id);
        assert(switchu::widgets::isWidgetTitleId(titleId));
        assert(switchu::widgets::widgetIdFromTitleId(titleId) == id);
    }
    assert(!switchu::widgets::isWidgetTitleId(0));
    assert(switchu::widgets::widgetIdFromTitleId(0) == 0);

    WidgetType parsed = WidgetType::Clock;
    assert(switchu::widgets::parseType("image_pin", parsed));
    assert(parsed == WidgetType::ImagePin);
    assert(!switchu::widgets::parseType("unknown", parsed));
    assert(switchu::widgets::parseType("now_playing", parsed));
    assert(parsed == WidgetType::NowPlaying);
    // A saved size that is not offered falls back to the 2x1 card.
    assert((switchu::widgets::validatedSize(
                WidgetType::NowPlaying, {1, 2}, AppLayoutMode::Grid) == WidgetSize{2, 1}));
    assert(switchu::widgets::parseType("spotify_playlists", parsed));
    assert(parsed == WidgetType::SpotifyPlaylists);

    // Filling a page: every cell once, the items in their order.
    using switchu::widgets::PageFillItem;
    const std::vector<WidgetSize> sizes(std::begin(switchu::widgets::kGameTileSizes),
                                        std::end(switchu::widgets::kGameTileSizes));
    const auto check = [&](int columns, int rows, const std::vector<PageFillItem>& items,
                           int wantEmpty) {
        std::vector<WidgetSize> fitting;
        for (const auto size : sizes)
            if (size.columns <= columns && size.rows <= rows) fitting.push_back(size);
        const auto plan = switchu::widgets::planPageFill(columns, rows, items, fitting);
        assert(plan.size() == items.size());
        std::vector<int> owner(static_cast<std::size_t>(columns * rows), -1);
        int last = -1;
        for (std::size_t i = 0; i < plan.size(); ++i) {
            const auto& spot = plan[i];
            assert(spot.cell > last); // reading order kept
            last = spot.cell;
            if (!items[i].resizable) assert(spot.size == items[i].size);
            else assert(switchu::widgets::isGameTileSize(spot.size.columns, spot.size.rows));
            const int column = spot.cell % columns, row = spot.cell / columns;
            assert(column + spot.size.columns <= columns && row + spot.size.rows <= rows);
            for (int dy = 0; dy < spot.size.rows; ++dy)
                for (int dx = 0; dx < spot.size.columns; ++dx) {
                    auto& cell = owner[static_cast<std::size_t>(spot.cell + dy * columns + dx)];
                    assert(cell == -1);
                    cell = static_cast<int>(i);
                }
        }
        const int empty = static_cast<int>(std::count(owner.begin(), owner.end(), -1));
        assert(empty == wantEmpty);
    };
    const PageFillItem game{true, {1, 1}};
    check(5, 3, std::vector<PageFillItem>(4, game), 0);
    check(5, 3, std::vector<PageFillItem>(7, game), 0);
    check(5, 3, std::vector<PageFillItem>(15, game), 0);
    check(5, 3, {game}, 5);                       // 5x2 at most: 10 of 15 cells
    check(5, 3, {{false, {2, 2}}, game, game, game}, 0);
    check(4, 2, std::vector<PageFillItem>(3, game), 0);
    check(6, 4, std::vector<PageFillItem>(5, game), 0);
    assert(switchu::widgets::planPageFill(2, 1, std::vector<PageFillItem>(3, game), sizes).empty());

    // Moving a tile. The id carries the size: columns * 10 + rows, times 1000.
    using switchu::widgets::placeTile;
    using Slots = std::vector<std::uint64_t>;
    using Moves = std::vector<std::pair<int, int>>;
    const auto sizeOf = [](std::uint64_t id) {
        return WidgetSize{static_cast<int>(id / 10000), static_cast<int>(id / 1000 % 10)};
    };
    {
        // Into an empty spot: the neighbours stay where they are.
        Slots slots(30, 0);
        slots[0] = 22001; slots[2] = 11002; slots[19] = 11003; slots[20] = 21004;
        Moves moves;
        Slots want = slots;
        want[0] = 0; want[17] = 22001;
        assert(placeTile(slots, 5, 3, sizeOf, 22001, 17, moves) == 17);
        assert(slots == want && moves.empty());
    }
    {
        // Onto a tile with room beside it: it steps aside, on its own page.
        Slots slots(30, 0);
        slots[0] = 22001; slots[16] = 11002;
        Moves moves;
        assert(placeTile(slots, 5, 3, sizeOf, 22001, 16, moves) == 16);
        assert(slots[15] == 11002 && moves == (Moves{{16, 15}}));
    }
    {
        // Same size on one page: they trade places.
        Slots slots(15, 0);
        slots[0] = 21001; slots[13] = 21002;
        Moves moves;
        assert(placeTile(slots, 5, 3, sizeOf, 21001, 13, moves) == 13);
        assert(slots[0] == 21002 && moves == (Moves{{13, 0}}));
    }
    {
        // The free cells are apart: a third tile moves too, so all fit.
        Slots slots = {21001, 0, 0, 0, 0, 21002, 0, 0, 11003, 0};
        Moves moves;
        assert(placeTile(slots, 5, 1, sizeOf, 21001, 5, moves) == 5);
        assert(slots == (Slots{0, 0, 0, 0, 0, 21001, 0, 21002, 0, 11003}));
        // No room on the page: what is underneath takes the place left behind.
        slots = {31001, 0, 0, 0, 0, 0, 21002, 0, 11003, 0};
        moves.clear();
        assert(placeTile(slots, 5, 1, sizeOf, 31001, 5, moves) == 5);
        assert(slots == (Slots{21002, 0, 0, 0, 0, 31001, 0, 0, 11003, 0}));
        // A full page and a tile from outside: refused, nothing touched.
        slots = {11001, 11002, 11003, 11004};
        const Slots before = slots;
        moves.clear();
        assert(placeTile(slots, 2, 2, sizeOf, 11005, 0, moves) == -1);
        assert(slots == before && moves.empty());
    }
    {
        // Growing: the neighbour steps aside while there is room on the page...
        using switchu::widgets::resizeTile;
        Slots slots(20, 0);
        slots[0] = 21001; slots[1] = 11002;
        Moves moves;
        assert(resizeTile(slots, 5, 2, sizeOf, 21001, moves) == 0);
        assert(slots[0] == 21001 && slots[1] == 0 && moves.size() == 1);
        // ...otherwise only the grown one leaves, to the next page or a new one.
        slots.assign(20, 0);
        for (int i = 0; i < 10; ++i) slots[i] = 11002 + i;
        slots[4] = 22001; slots[10] = 11050;
        Slots want = slots;
        want[4] = 0; want[11] = 22001;
        moves.clear();
        assert(resizeTile(slots, 5, 2, sizeOf, 22001, moves) == 11);
        assert(slots == want && moves.empty());
        slots.assign(4, 11002); slots[0] = 21001;
        assert(resizeTile(slots, 2, 2, sizeOf, 21001, moves) == 4);
        assert(slots.size() == 8 && slots[0] == 0 && slots[4] == 21001);
        assert(resizeTile(slots, 2, 2, sizeOf, 11099, moves) == -1);
    }
    // Any move on any page: nothing lost, repeated, overlapped or off the page,
    // and a drop on free cells touches nobody.
    std::srand(7);
    int placed = 0, refusedWithRoom = 0;
    const auto cover = [&](const Slots& slots, int columns, int rows) {
        std::vector<std::uint64_t> owner(slots.size(), 0);
        for (int i = 0; i < static_cast<int>(slots.size()); ++i) {
            if (slots[i] == 0) continue;
            const auto size = sizeOf(slots[i]);
            const int local = i % (columns * rows);
            assert(local % columns + size.columns <= columns && local / columns + size.rows <= rows);
            for (int y = 0; y < size.rows; ++y)
                for (int x = 0; x < size.columns; ++x) {
                    auto& cell = owner[i + y * columns + x];
                    assert(cell == 0);
                    cell = slots[i];
                }
        }
        return owner;
    };
    for (int round = 0; round < 6000; ++round) {
        const int grids[][2] = {{5, 3}, {4, 2}, {3, 5}, {8, 5}, {6, 4}};
        const auto [columns, rows] = grids[round % 5];
        const int perPage = columns * rows;
        Slots slots(static_cast<std::size_t>(perPage * 2), 0);
        int id = 1;
        for (int tries = 0; tries < perPage; ++tries) {
            const auto size = sizes[std::rand() % sizes.size()];
            const int cell = std::rand() % static_cast<int>(slots.size());
            const int local = cell % perPage;
            if (local % columns + size.columns > columns || local / columns + size.rows > rows)
                continue;
            const auto owner = cover(slots, columns, rows);
            bool free = true;
            for (int y = 0; y < size.rows; ++y)
                for (int x = 0; x < size.columns; ++x)
                    free = free && owner[cell + y * columns + x] == 0;
            if (free) slots[cell] = (size.columns * 10 + size.rows) * 1000 + id++;
        }
        Slots ids;
        for (const auto value : slots) if (value) ids.push_back(value);
        if (ids.empty()) continue;
        const auto held = ids[std::rand() % ids.size()];
        const int target = std::rand() % static_cast<int>(slots.size());
        const Slots before = slots;
        Moves moves;
        const int at = placeTile(slots, columns, rows, sizeOf, held, target, moves);
        if (at < 0) {
            assert(slots == before && moves.empty());
            ++refusedWithRoom;
            continue;
        }
        ++placed;
        const auto size = sizeOf(held);
        const auto owner = cover(slots, columns, rows);
        assert(slots[at] == held && owner[target] == held);
        Slots after;
        for (const auto value : slots) if (value) after.push_back(value);
        std::sort(ids.begin(), ids.end());
        std::sort(after.begin(), after.end());
        assert(ids == after);
        const auto ownerBefore = cover(before, columns, rows);
        const int local = target % perPage;
        bool free = local % columns + size.columns <= columns && local / columns + size.rows <= rows;
        for (int y = 0; free && y < size.rows; ++y)
            for (int x = 0; x < size.columns; ++x) {
                const auto who = ownerBefore[target + y * columns + x];
                free = free && (who == 0 || who == held);
            }
        if (free) assert(at == target && moves.empty());
        for (const auto& [previous, current] : moves)
            assert(slots[current] == before[previous]);
    }
    assert(placed > 5000);
    using switchu::widgets::kCoveredCell, switchu::widgets::kFreeCell;
    // A group's tiles, in their order: the first place with room, no page left empty.
    assert(switchu::widgets::packTiles({}, 5, 3).empty());
    assert((switchu::widgets::packTiles({{2, 2}, {1, 1}, {2, 1}, {1, 1}}, 3, 2) == std::vector<int>{
        0, kCoveredCell, 1, kCoveredCell, kCoveredCell, 3, 2, kCoveredCell, kFreeCell, kFreeCell, kFreeCell, kFreeCell}));
    assert((switchu::widgets::packTiles({{9, 9}}, 2, 1) == std::vector<int>{0, kCoveredCell})); // no larger than the page
    std::printf("moves: %d placed, %d refused\n", placed, refusedWithRoom);
}
