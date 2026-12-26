#pragma once

#include <cstdint>
#include <span>

enum class AppLayoutMode : std::uint8_t {
    Grid,
    DynamicLine,
};

// The covers of the one-row view (saved in the config as its number).
enum class RowShape : std::uint8_t {
    Square,
    Tall,
    Wide,
    // In a shell, turned at the sides. The icon on a cartridge or a card...
    Cartridge,
    CardDs,
    Card3ds,
    Case, // ...the tall cover in a box
    Gb,
    Gba, // the wide art
    Nes, // the tall cover
    N64,
    Mixed, // each game in its own
    CaseBand, // the box, with a band over the cover
    CaseSquare, // a box for the icon
    Disc, // the icon printed on it
    CardSwitch, // the Cartridge again, its label with a red band,
    CardSwitchTall, // with the tall cover,
    CardSwitchTint, // or with the band in the colour chosen, on a dark body
};
constexpr int kRowShapes = 18;
// As the player goes through them: flat, each its own, those with versions, the
// other cartridges, a disc.
constexpr RowShape kRowShapeOrder[kRowShapes] = {
    RowShape::Square, RowShape::Tall, RowShape::Wide, RowShape::Mixed,
    RowShape::Cartridge, RowShape::CardSwitch, RowShape::CardSwitchTall, RowShape::CardSwitchTint,
    RowShape::CaseSquare, RowShape::Case, RowShape::CaseBand,
    RowShape::Card3ds, RowShape::CardDs, RowShape::Gb, RowShape::Gba, RowShape::Nes, RowShape::N64, RowShape::Disc,
};
constexpr int kFlatShapes = 3; // the first ones there
constexpr int kFirstShell = kFlatShapes + 1; // from here on, a game can have it as its own
constexpr int kGameShells = kRowShapes - kFirstShell;

constexpr bool isShell(RowShape shape) { return shape >= RowShape::Cartridge; }
constexpr bool isGameBox(RowShape shape) {
    return shape == RowShape::Case || shape == RowShape::CaseBand || shape == RowShape::CaseSquare;
}

// One cartridge in four versions, one box in three and the two cards alike: the
// lists have one of each, for them all.
constexpr RowShape kSwitchCards[] = {RowShape::Cartridge, RowShape::CardSwitch, RowShape::CardSwitchTall,
                                     RowShape::CardSwitchTint};
constexpr bool isSwitchCard(RowShape shape) {
    for (const RowShape card : kSwitchCards)
        if (card == shape) return true;
    return false;
}
constexpr RowShape kGameBoxes[] = {RowShape::CaseSquare, RowShape::Case, RowShape::CaseBand};
constexpr RowShape kDsCards[] = {RowShape::Card3ds, RowShape::CardDs};
constexpr bool isDsCard(RowShape shape) { return shape == RowShape::Card3ds || shape == RowShape::CardDs; }
constexpr std::span<const RowShape> kShapeFamilies[] = {kSwitchCards, kGameBoxes, kDsCards};
constexpr std::span<const RowShape> versionsOf(RowShape shape) { // none: it has no others
    if (isSwitchCard(shape)) return kSwitchCards;
    if (isGameBox(shape)) return kGameBoxes;
    if (isDsCard(shape)) return kDsCards;
    return {};
}
constexpr RowShape listedShape(RowShape shape) {
    return isSwitchCard(shape) ? RowShape::CardSwitch : isGameBox(shape) ? RowShape::Case
        : isDsCard(shape) ? RowShape::Card3ds : shape;
}

// Its text in the settings and in HOME's menu; no key, the same everywhere.
struct RowShapeName { const char* key; const char* name; };
constexpr RowShapeName rowShapeName(RowShape shape) {
    switch (shape) {
    case RowShape::Tall:      return {"game.tile_tall", "Tall"};
    case RowShape::Wide:      return {"game.tile_wide", "Wide"};
    case RowShape::Cartridge:
    case RowShape::CardSwitch:
    case RowShape::CardSwitchTall:
    case RowShape::CardSwitchTint: return {"", "Switch"};
    case RowShape::CardDs:
    case RowShape::Card3ds:   return {"", "3DS"};
    case RowShape::Case:
    case RowShape::CaseBand:
    case RowShape::CaseSquare: return {"game.tile_box", "Box"};
    case RowShape::Disc:      return {"game.tile_disc", "Disc"};
    case RowShape::Gb:        return {"", "Game Boy"};
    case RowShape::Gba:       return {"", "GBA"};
    case RowShape::Nes:       return {"", "NES"};
    case RowShape::N64:       return {"", "N64"};
    case RowShape::Mixed:     return {"game.tile_mixed", "Per game"};
    case RowShape::Square: break;
    }
    return {"game.tile_square", "Square"};
}

constexpr RowShapeName shapeVersionName(RowShape version) {
    switch (version) {
    case RowShape::Card3ds:        return {"", "3DS"}; // a whole name (settings::shells::shapeName)
    case RowShape::CardDs:         return {"", "DS"};
    case RowShape::CaseSquare:     return {"game.box_square", "Square"};
    case RowShape::Case:           return {"game.box_tall", "Tall"};
    case RowShape::CaseBand:       return {"game.box_band", "With band"};
    case RowShape::CardSwitch:     return {"game.card_red_band", "Red band"};
    case RowShape::CardSwitchTall: return {"game.card_tall", "Tall cover"};
    case RowShape::CardSwitchTint: return {"game.card_color_band", "Color band"};
    default:                       return {"game.card_classic", "Classic"};
    }
}

// The art each shape loads (Mixed: that of each game's own).
constexpr RowShape artShapeOf(RowShape shape) {
    switch (shape) {
    case RowShape::Case:
    case RowShape::CaseBand:
    case RowShape::CardSwitchTall:
    case RowShape::Nes: return RowShape::Tall;
    case RowShape::Gba: return RowShape::Wide;
    case RowShape::Mixed: return shape;
    default: return isShell(shape) ? RowShape::Square : shape;
    }
}
// The rows where folders and widgets are as tall as the covers.
constexpr bool isPosterRow(RowShape shape) {
    return shape == RowShape::Tall || shape == RowShape::Case || shape == RowShape::CaseBand;
}

// The colour of a shell, in one number: as a folder's (FolderPalette), or
constexpr int kShellOwnColor = -1;   // the one that shell has,
constexpr int kShellCoverColor = -2; // the main one of the game's cover,
constexpr int kShellSameColor = -3;  // or, for one game, that of the others.

// A tile of the row, in canvas pixels: its size at scale 1, the scales it goes
// through, and how far apart the tiles are (first step beside the focused one).
struct RowTile {
    float width, height;
    float scaleFocus, scaleNear, scaleFar;
    float stepFocus, stepSide;
};

constexpr RowTile rowTile(RowShape shape) {
    switch (shape) {
    case RowShape::Tall:  return {284.f, 426.f, 1.08f, 0.84f, 0.76f, 302.f, 258.f};
    // 460x215 art inside the tile's 8 px frame.
    case RowShape::Wide:  return {360.f, 177.f, 1.18f, 0.92f, 0.86f, 408.f, 337.f};
    // Turned, the ones at the sides take less room than their width.
    case RowShape::Cartridge:
    case RowShape::CardSwitch:
    case RowShape::CardSwitchTall:
    case RowShape::CardSwitchTint: return {232.f, 330.f, 1.16f, 0.90f, 0.82f, 258.f, 186.f};
    case RowShape::CardDs:
    case RowShape::Card3ds: return {244.f, 268.f, 1.16f, 0.90f, 0.82f, 270.f, 207.f};
    // The cover fills them (GlossyIcon::cartridgeLabel).
    case RowShape::Case:  return {262.f, 395.5f, 1.10f, 0.86f, 0.78f, 276.f, 202.f};
    case RowShape::CaseBand: return {248.f, 413.5f, 1.10f, 0.86f, 0.78f, 262.f, 192.f};
    case RowShape::CaseSquare: return {244.f, 251.f, 1.16f, 0.90f, 0.82f, 270.f, 207.f};
    case RowShape::Disc:  return {250.f, 250.f, 1.16f, 0.90f, 0.82f, 272.f, 209.f};
    case RowShape::Gb:    return {244.f, 280.f, 1.16f, 0.90f, 0.82f, 270.f, 207.f};
    case RowShape::Gba:   return {330.f, 193.f, 1.16f, 0.90f, 0.82f, 360.f, 272.f};
    case RowShape::Nes:   return {270.f, 300.f, 1.16f, 0.90f, 0.82f, 298.f, 226.f};
    case RowShape::N64:   return {330.f, 214.f, 1.16f, 0.90f, 0.82f, 360.f, 272.f};
    // Even steps, for the widest a game can have there (mixedTile).
    case RowShape::Mixed: return {290.f, 330.f, 1.16f, 0.90f, 0.82f, 320.f, 240.f};
    case RowShape::Square: break;
    }
    return {196.f, 196.f, 1.18f, 0.92f, 0.86f, 236.f, 178.f};
}

// A game's own shell on the row of all of them: its size, the row's steps.
constexpr RowTile mixedTile(RowShape shell) {
    RowTile row = rowTile(RowShape::Mixed);
    const RowTile own = rowTile(shell);
    const float fit = own.width > row.width ? row.width / own.width : 1.f;
    row.width = own.width * fit;
    row.height = own.height * fit;
    return row;
}

// The games of an open folder on the grid, when it is a card case: none, or one
// of the shells for an icon or near it (saved in the config as its number).
constexpr RowShape kFolderShellOrder[] = { // a new one goes last (the boxes for a tall cover are not among them)
    RowShape::Square, RowShape::Cartridge, RowShape::CardDs, RowShape::Card3ds, RowShape::Gb, RowShape::Gba,
    RowShape::Nes, RowShape::N64, RowShape::CaseSquare, RowShape::Disc, RowShape::CardSwitch,
    RowShape::CardSwitchTall, RowShape::CardSwitchTint,
};
constexpr int kFolderShells = sizeof(kFolderShellOrder) / sizeof(kFolderShellOrder[0]);
constexpr RowShape folderShell(int choice) {
    return choice > 0 && choice < kFolderShells ? kFolderShellOrder[choice] : RowShape::Square;
}
// As the player goes through them: the versions of a cartridge, together.
constexpr int kFolderShellShown[kFolderShells] = {0, 1, 10, 11, 12, 8, 3, 2, 4, 5, 6, 7, 9};
constexpr int folderShellPlace(int choice) {
    for (int i = 0; i < kFolderShells; ++i)
        if (kFolderShellShown[i] == choice) return i;
    return 0;
}
// How much taller than wide they are there: a cartridge has to be shorter than
// on the row, or its art would be tiny.
constexpr float folderShellAspect(RowShape shell) {
    if (isSwitchCard(shell)) return 1.24f;
    if (isDsCard(shell)) return 1.1f;
    const RowTile tile = rowTile(shell);
    return tile.height / tile.width;
}

// HOME's three views, each with its own "My order" and its own hidden software.
enum class HomeView : unsigned { Grid, Row, Cartridges };
inline constexpr unsigned kEveryHomeView = 0b111;
inline constexpr unsigned homeViewBit(HomeView view) { return 1u << static_cast<unsigned>(view); }
// The views the player switched off: never all of them.
constexpr unsigned hiddenHomeViews(unsigned hidden) {
    hidden &= kEveryHomeView;
    return hidden == kEveryHomeView ? 0u : hidden;
}
// Where changing the view goes from one: itself when there is no other.
// (A card case has no shelves of its own.)
constexpr HomeView nextHomeView(HomeView from, unsigned hidden, bool shelves) {
    for (unsigned step = 1; step < 3; ++step) {
        const auto view = static_cast<HomeView>((static_cast<unsigned>(from) + step) % 3);
        if (!(hidden & homeViewBit(view)) && (shelves || view != HomeView::Cartridges)) return view;
    }
    return from;
}

// The cells a game takes on the shelves, by the shell it has.
struct ShellCells { int columns, rows; };
constexpr ShellCells shellCells(RowShape shell) {
    const float aspect = folderShellAspect(shell);
    return aspect > 1.4f ? ShellCells{1, 2} : aspect < 0.7f ? ShellCells{2, 1} : ShellCells{1, 1};
}

constexpr float kCartridgeTurn = 0.59f; // 34 degrees, looking at the focused one
constexpr float kCartridgeDepth = 0.12f; // of its width
constexpr float shellDepth(RowShape shell) { return shell == RowShape::Disc ? 0.03f : kCartridgeDepth; }
