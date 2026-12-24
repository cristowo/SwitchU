#include "core/WidgetStore.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <vector>
#include <cassert>
#include <string>

using switchu::widgets::WidgetSize;
using switchu::widgets::WidgetType;

int main() {
    constexpr std::array types{
        WidgetType::Clock,
        WidgetType::RecentlyPlayed,
        WidgetType::RecentPlaytime,
        WidgetType::RandomScreenshot,
        WidgetType::ImagePin,
        WidgetType::Batteries,
        WidgetType::NowPlaying,
        WidgetType::Calendar,
        WidgetType::SpotifyPlaylists,
    };

    for (const WidgetType type : types) {
        const auto singleRow = switchu::widgets::supportedSizes(
            type, AppLayoutMode::DynamicLine);
        if (type == WidgetType::RecentlyPlayed || type == WidgetType::RecentPlaytime ||
            type == WidgetType::Batteries || type == WidgetType::NowPlaying ||
            type == WidgetType::RandomScreenshot || type == WidgetType::Calendar ||
            type == WidgetType::SpotifyPlaylists) {
            assert(singleRow.empty());
            assert((switchu::widgets::validatedSize(
                        type, {2, 1}, AppLayoutMode::DynamicLine) == WidgetSize{0, 0}));
        } else {
            assert(singleRow.size() == 1);
            assert((singleRow.front() == WidgetSize{1, 1}));
            assert((switchu::widgets::validatedSize(
                        type, {2, 2}, AppLayoutMode::DynamicLine) == WidgetSize{1, 1}));
        }
    }

    assert(switchu::widgets::supportedSizes(
               WidgetType::Clock, AppLayoutMode::Grid).size() == 2);
    const auto recentlyPlayed = switchu::widgets::supportedSizes(
        WidgetType::RecentlyPlayed, AppLayoutMode::Grid);
    assert(recentlyPlayed.size() == 1);
    assert((recentlyPlayed.front() == WidgetSize{2, 1}));
    assert(switchu::widgets::supportedSizes(
               WidgetType::RandomScreenshot, AppLayoutMode::Grid).empty());
    assert((switchu::widgets::supportedSizes(
                WidgetType::RecentPlaytime, AppLayoutMode::Grid) ==
            std::vector<WidgetSize>{{2, 1}}));
    assert((switchu::widgets::supportedSizes(
                WidgetType::Batteries, AppLayoutMode::Grid) ==
            std::vector<WidgetSize>{{2, 1}, {2, 2}}));
    assert((switchu::widgets::validatedSize(
                WidgetType::Clock, {2, 2}, AppLayoutMode::Grid) == WidgetSize{1, 1}));
    assert((switchu::widgets::validatedSize(
                WidgetType::ImagePin, {1, 2}, AppLayoutMode::Grid) == WidgetSize{1, 2}));

    assert((switchu::widgets::validatedSize(
                WidgetType::Calendar, {2, 1}, AppLayoutMode::Grid) == WidgetSize{2, 2}));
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
    assert((switchu::widgets::supportedSizes(
                WidgetType::NowPlaying, AppLayoutMode::Grid) ==
            std::vector<WidgetSize>{{2, 1}, {1, 1}, {2, 2}}));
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
}
