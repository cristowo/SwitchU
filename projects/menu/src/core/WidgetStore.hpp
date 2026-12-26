#pragma once

#include <functional>
#include "AppLayoutMode.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace switchu::widgets {

enum class WidgetType : std::uint8_t {
    Clock,
    RecentlyPlayed,
    ImagePin, // a photo, or a pinned playlist (its asset is under pins/)
    Batteries,
    NowPlaying,
    Calendar,
    SpotifyPlaylists,
    Profile,
    RandomGame,
    Storage,
    Note,
    Countdown,
    Pin, // a PNG cut out along its shape (core/PinArt.hpp)
};

/// Every type, in the order they are offered.
inline constexpr WidgetType kWidgetTypes[] = {
    WidgetType::RecentlyPlayed, WidgetType::RandomGame,
    WidgetType::NowPlaying, WidgetType::SpotifyPlaylists,
    WidgetType::ImagePin, WidgetType::Pin,
    WidgetType::Clock, WidgetType::Calendar, WidgetType::Batteries,
    WidgetType::Storage, WidgetType::Profile,
    WidgetType::Note, WidgetType::Countdown,
};

/// Styles are saved as their index; 0 is each type's look from before styles.
enum class ClockStyle : int { Digital, Analog, Flip };
enum class RecentStyle : int { Banner, Card };
enum class MusicStyle : int { Cover, Turntable, Sleeve, Cassette };
enum class PlaylistStyle : int { Record, Cover };
int styleCount(WidgetType type);
/// Which of a game's pictures a photo shows; any of them on any shape.
/// Shape: the one that shape asks for. Saved as their index.
enum class PhotoArt : int { Shape, Square, Icon, Wide, Hero, Poster };

struct WidgetSize {
    int columns = 1;
    int rows = 1;

    bool operator==(const WidgetSize&) const = default;
};

/// A game's tile sizes, by the face they show (cells are square):
/// - square, the icon: 1x1, 2x2, 3x3;
/// - wide, the hero with the logo: 2x1 and 4x2 (~2:1), 5x2 (~2.6:1), 3x1
///   (~3.3:1, the hero's own shape) and 3x2 (~1.5:1: a wide cover loses its
///   sides there, the hero keeps its logo whole);
/// - tall, the 2:3 poster: 2x3, 3x4 on grids of four rows or more, and 1x2
///   (narrower than a poster: its sides are cut, ~70% of it shows).
/// 1x3 stays out (half a poster).
inline constexpr WidgetSize kGameTileSizes[] = {
    {1, 1}, {2, 2}, {3, 3},
    {2, 1}, {3, 1}, {3, 2}, {4, 2}, {5, 2},
    {1, 2}, {2, 3}, {3, 4},
};

inline constexpr bool isGameTileSize(int columns, int rows) {
    for (const auto& size : kGameTileSizes)
        if (size.columns == columns && size.rows == rows)
            return true;
    return false;
}

inline constexpr bool isLandscapeWideGameTile(int columns, int rows) {
    return (columns == 2 && rows == 1) || (columns == 3 && rows == 1) ||
           (columns == 3 && rows == 2) ||
           (columns == 4 && rows == 2) || (columns == 5 && rows == 2);
}

inline constexpr bool isTallPosterGameTile(int columns, int rows) {
    return (columns == 2 && rows == 3) || (columns == 3 && rows == 4) ||
           (columns == 1 && rows == 2);
}

inline constexpr bool isLandscapeWideGameTile(WidgetSize size) {
    return isLandscapeWideGameTile(size.columns, size.rows);
}

inline constexpr bool isTallPosterGameTile(WidgetSize size) {
    return isTallPosterGameTile(size.columns, size.rows);
}

inline constexpr int kPinNoBorder = -1;
inline constexpr int kPinWhite = 0x1ECECEF; // the white of ColorPalette
inline constexpr int kFrameWood = 0x18A5A34;

struct Widget {
    std::uint32_t id = 0;
    WidgetType type = WidgetType::Clock;
    WidgetSize size;
    std::string assetRef;
    int refreshSeconds = 60;
    int style = 0;
    std::string text;           // the note; the countdown's or the photo's name
    int date = 0;               // the countdown's day, as yyyymmdd
    std::uint64_t gameId = 0;   // a photo: the game it shows and opens
    // How a photo fills its tile. Not filled (the look from before): whole.
    bool fill = false;
    float zoom = 1.f;           // 1-3
    float focusX = 0.5f, focusY = 0.5f;
    bool logo = false;          // its game's logo over it
    std::array<PhotoArt, 3> art{}; // by shape: square, wide, tall
    int border = kPinWhite;     // a pin's, or a photo's frame: a folder's colour (FolderPalette), or none
    // A photo, a pin and the last game: A starts the game.
    bool launch = true;
    std::uint64_t launchId = 0; // a photo or a pin: that game rather than the one it shows
};

inline constexpr std::size_t kMaxWidgetText = 200;

/// Days from today to a yyyymmdd date (negative: gone by).
int daysUntil(int date, int year, int month, int day);

struct RecentActivity {
    std::uint64_t titleId = 0;
    std::string title;
    std::int64_t launchedAt = 0;
    std::int64_t sessionMeasuredAt = 0;
    std::uint64_t recentSeconds = 0;
    std::uint64_t totalSeconds = 0;
};

inline constexpr std::uint64_t kWidgetTitleIdPrefix = 0xF200000000000000ULL;

inline constexpr std::uint64_t widgetTitleId(std::uint32_t widgetId) {
    return kWidgetTitleIdPrefix | static_cast<std::uint64_t>(widgetId);
}

inline constexpr bool isWidgetTitleId(std::uint64_t value) {
    return (value & 0xFFFFFFFF00000000ULL) == kWidgetTitleIdPrefix;
}

inline constexpr std::uint32_t widgetIdFromTitleId(std::uint64_t value) {
    return isWidgetTitleId(value) ? static_cast<std::uint32_t>(value) : 0;
}

const char* typeKey(WidgetType type);
bool parseType(const std::string& value, WidgetType& type);
std::vector<WidgetSize> supportedSizes(WidgetType type, AppLayoutMode layout);

/// One tile of a page, for planPageFill(), in the page's order.
struct PageFillItem {
    bool resizable = false; // a game: any of the sizes offered
    WidgetSize size{1, 1};  // anything else keeps this one
};
struct PageFillSpot {
    int cell = 0;           // top-left cell, row-major within the page
    WidgetSize size{1, 1};
};
/// Sizes and places for a page's tiles, in their order, so they cover it:
/// the fewest empty cells, then as many different sizes as it can (a page of
/// equal tiles is what the user had), then sizes earlier in
/// kPageFillPriority, then the larger ones first. Empty when the items do not
/// fit on the page at all.
inline constexpr WidgetSize kPageFillPriority[] = {
    {1, 1}, {1, 2}, {2, 2}, {2, 1}, {3, 1}, {2, 3}, {3, 3}, {3, 2}, {4, 2}, {5, 2}, {3, 4},
};
std::vector<PageFillSpot> planPageFill(int columns, int rows,
                                       const std::vector<PageFillItem>& items,
                                       const std::vector<WidgetSize>& gameSizes);
WidgetSize validatedSize(WidgetType type, WidgetSize requested, AppLayoutMode layout);
// month is 1-12.
int calendarDaysInMonth(int year, int month);
// Empty cells before the 1st, from any known day of the month. Weekdays are 0-6, Sunday first.
int calendarLeadingBlanks(int monthDay, int weekday, int firstWeekday);

// The first cell from `from` on (then from the start) where a tile of this size
// fits inside one page of columns x rows without touching a taken cell; -1: none.
int freeSpot(const std::vector<bool>& taken, int columns, int rows, WidgetSize size, int from);

// These tiles in their order, each in the first place with room for the whole of
// it. One cell per place of as many whole pages as it takes: the tile whose
// top-left it is, kFreeCell, or kCoveredCell (the rest of a tile).
inline constexpr int kFreeCell = -1, kCoveredCell = -2;
std::vector<int> packTiles(const std::vector<WidgetSize>& sizes, int columns, int rows);

// Puts `held` with its top-left at `target` (pulled inside the page) in `slots`,
// where each id sits on its tile's top-left cell. Only the tiles underneath give
// way: a same-size one trades places, the others step aside to the nearest
// room; when that is not enough the rest of the page shuffles, and last they go
// to the page the held tile left. `held` may be new to the slots. Returns its
// cell, or -1 with `slots` untouched when there is no room. `moves` gets the
// (previous, new) cells of the tiles that gave way.
int placeTile(std::vector<std::uint64_t>& slots, int columns, int rows,
              const std::function<WidgetSize(std::uint64_t)>& sizeOf,
              std::uint64_t held, int target,
              std::vector<std::pair<int, int>>& moves);

// Settles a tile whose size changed (`sizeOf` gives the new one): it stays,
// with the tiles beside it stepping aside, while the page has room. If not, it
// goes alone to the next page that does, or to a new one. Returns its cell, or
// -1 when it is not in the slots.
int resizeTile(std::vector<std::uint64_t>& slots, int columns, int rows,
               const std::function<WidgetSize(std::uint64_t)>& sizeOf,
               std::uint64_t id, std::vector<std::pair<int, int>>& moves);

/// Preferred game/folder tile sizes in demotion order (largest → 1×1).
/// Starts at `preferred` (legacy 3×2 normalized to 2×2), then steps down the
/// ladder so a 4×2 can become 2×2 / 2×1 before 1×1. Never writes storage.
std::vector<WidgetSize> gameTileDemotionChain(WidgetSize preferred);

/// Largest size in the demotion chain that fits inside gridCols×gridRows.
WidgetSize demoteGameTileToFit(WidgetSize preferred, int gridColumns, int gridRows);

/// Largest supported widget size that fits the grid, preferring `requested`
/// when it already fits (validated first). Session-only — does not persist.
WidgetSize demoteWidgetTileToFit(WidgetType type, WidgetSize requested,
                                 AppLayoutMode layout,
                                 int gridColumns, int gridRows);

class WidgetStore final {
public:
    static constexpr const char* kPath = "sdmc:/config/SwitchU/widgets/widgets.json";
    static constexpr const char* kTempPath = "sdmc:/config/SwitchU/widgets/widgets.tmp";
    static constexpr const char* kBackupPath = "sdmc:/config/SwitchU/widgets/widgets.bak";
    static constexpr const char* kAssetRoot = "sdmc:/config/SwitchU/widgets/assets";

    bool load();
    // durable=false skips the SD commits: for the recent-activity saves around
    // a launch or a return, where only that entry is new and a lag spike is
    // the price. The menu's exit and every power action commit afterwards.
    bool save(bool durable = true) const;
    // The same as save(false), for a worker: the text is taken now, the SD is
    // written when the task runs (~150 ms that used to freeze a frame). A save
    // made after this one is never overwritten by it.
    std::function<void()> saveTask() const;

    const std::vector<Widget>& all() const { return m_widgets; }
    Widget* find(std::uint32_t id);
    const Widget* find(std::uint32_t id) const;
    // Adds a copy of it (its id is given here), or replaces the one with its
    // id. 0: refused (too many, or an unsafe picture path).
    std::uint32_t create(Widget widget);
    bool update(Widget widget);
    bool remove(std::uint32_t id);

    const RecentActivity& recentActivity() const { return m_recent; }
    void recordLaunch(std::uint64_t titleId, std::string title,
                      std::int64_t launchedAt);
    void updateRecentDuration(std::int64_t now);
    void setTotalSeconds(std::uint64_t seconds) { m_recent.totalSeconds = seconds; }

private:
    std::string serialize() const;
    static bool write(const std::string& text, bool durable, std::size_t count,
                      std::uint64_t sequence);
    std::vector<Widget> m_widgets;
    RecentActivity m_recent;
    std::uint32_t m_nextId = 1;
};

} // namespace switchu::widgets
