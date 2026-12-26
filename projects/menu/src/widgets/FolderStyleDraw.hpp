#pragma once

#include "core/AppLayoutMode.hpp"
#include <nxui/core/Silhouette.hpp>
#include <nxui/core/Types.hpp>
#include <nxui/Theme.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace nxui {
class Font;
class Renderer;
class Texture;
}

namespace switchu::folders {

/// Live peek icons: up to 5×2 (10) for large grid folder tiles, up to 18 in
/// the card case. Single-row baked composites still use the first 6 in a
/// fixed 2×3 mosaic.
inline constexpr int kFolderPeekMax = 18;
inline constexpr int kFolderPeekCompositeSlots = 6;
inline constexpr int kFolderPeekMaxColumns = 5;
inline constexpr int kFolderPeekMaxRows = 3;

/// Peek mosaic for a HOME folder tile span (not always 1:1 with the span).
inline constexpr void folderPeekGridForSpan(int spanColumns, int spanRows,
                                           int& outColumns, int& outRows) {
    // 2×1 is wide enough for three icons in a row.
    if (spanColumns == 2 && spanRows == 1) {
        outColumns = 3;
        outRows = 1;
        return;
    }
    // 4×2 has room for an extra column of peeks.
    if (spanColumns == 4 && spanRows == 2) {
        outColumns = 5;
        outRows = 2;
        return;
    }
    outColumns = std::clamp(spanColumns, 1, kFolderPeekMaxColumns);
    outRows = std::clamp(spanRows, 1, kFolderPeekMaxRows);
}

/// The slots of the card case: as many as its games need, so that each is as
/// large as it can be; of those that would be too small to tell, only the first
/// ones. For a tile of 170 canvas pixels.
struct CaseGrid { int columns, rows; float card; };
inline constexpr float kCardAspect = 1.1f, kCardGap = 2.8f, kLeastCard = 42.f;
inline CaseGrid caseGrid(int games, float width, float height) {
    CaseGrid best{1, 1, 0.f};
    for (int count = games > 0 ? std::min(games, kFolderPeekMax) : 6; count > 0; --count) {
        best.card = 0.f;
        for (int columns = 1; columns <= count; ++columns) {
            const int rows = (count + columns - 1) / columns;
            const float card = std::min((width - kCardGap * (columns + 1)) / columns,
                                        (height - kCardGap * (rows + 1)) / rows / kCardAspect);
            if (card > best.card + 0.5f || (card > best.card - 0.5f && columns * rows < best.columns * best.rows))
                best = {columns, rows, card};
        }
        if (best.card >= kLeastCard) break;
    }
    return best;
}

struct FolderStyleDrawArgs {
    nxui::Renderer* renderer = nullptr;
    nxui::Rect bounds{};
    float radius = 18.f;
    float scale = 1.f;
    float opacity = 1.f;
    int styleIndex = 0;
    nxui::Color accent{};
    nxui::ThemeMode themeMode = nxui::ThemeMode::Dark;
    nxui::Font* font = nullptr;
    const std::string* title = nullptr;
    nxui::Texture* cover = nullptr;
    /// Folder's SteamGridDB logo, opted in per folder: replaces covers and name.
    nxui::Texture* logo = nullptr;
    /// Small member icons when no custom folder poster/hero is set.
    std::array<nxui::Texture*, kFolderPeekMax> peekCovers{};
    int peekCoverCount = 0;
    /// Peek mosaic for the folder tile (2×1→3×1, 4×2→5×2, else span).
    int peekColumns = 2;
    int peekRows = 3;
    bool showCover = false;
    bool focused = false;
    bool drawName = true;
    bool schematicPlaceholder = false;
    /// Dynamic Line + posters: draw portrait-tuned chrome in a tall 2:3 tile.
    bool posterAspect = false;
    /// True when `cover` is the folder's own SteamGridDB poster (single inset).
    bool coverIsFolderPoster = false;
    /// True when `cover` is a baked 2×3 peek mosaic (draw into peek content rect).
    bool coverIsPeekComposite = false;
    /// HOME tile span (1×1, 2×1, 2×2, 4×2, 2×3, …) for layout/title scale.
    int tileColumns = 1;
    int tileRows = 1;
    /// The solid ones (folderStyleIsSolid): how far they are turned (nxui::Tilt)
    /// and open, 0 closed, 1 all of it. The card case: its games, as many as the
    /// folder has while their icons load, each in its shell (Square, a plain card).
    nxui::Vec2 turn{};
    float open = 1.f;
    int games = 0;
    struct Shell { RowShape shape = RowShape::Square; nxui::Color color{}; };
    std::array<Shell, kFolderPeekMax> shells{};
};

void drawFolderStyle(const FolderStyleDrawArgs& args);

/// What a solid one drawn in `bounds` covers on the screen; empty, a rounded rect.
nxui::Silhouette solidFolderOutline(int style, const nxui::Rect& bounds, float radius, const nxui::Vec2& turn,
                                    float open);

/// The card case around the games of an open folder: what goes behind them.
/// `cells` are the games' own places inside `full`; without columns (the
/// one-row view) it is a case with no slots.
struct OpenCase {
    nxui::Rect full{};  ///< The whole of it, at rest.
    nxui::Rect cells{}; ///< From the first slot to the last.
    int columns = 0;
    int rows = 0;
    float cellWidth = 0.f;
    float cellHeight = 0.f;
    float cellRadius = 0.f;
};

/// The art of a game that stands for any other, in a preview.
nxui::Color schematicGame(int index, float opacity);

/// How much of the folder's colour the plate behind its games has, and its edge.
inline constexpr float kPlateTint = 0.28f;
inline constexpr float kPlateEdge = 0.55f;

/// Drawn in `bounds`, which is not `full` while the folder opens or closes.
void drawOpenCase(nxui::Renderer& ren, const OpenCase& plan, const nxui::Rect& bounds, float radius,
                  const nxui::Color& accent, float opacity);

} // namespace switchu::folders
