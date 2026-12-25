#pragma once

#include <cstdint>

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
};
constexpr int kRowShapes = 15;
// As the player goes through them: flat, cartridges, boxes, a disc, each its own.
constexpr RowShape kRowShapeOrder[kRowShapes] = {
    RowShape::Square, RowShape::Tall, RowShape::Wide,
    RowShape::Cartridge, RowShape::CardDs, RowShape::Card3ds, RowShape::Gb, RowShape::Gba,
    RowShape::Nes, RowShape::N64, RowShape::CaseSquare, RowShape::Case, RowShape::CaseBand, RowShape::Disc,
    RowShape::Mixed,
};
constexpr int kFlatShapes = 3; // the first ones there; the next eleven, a game can have as its own
constexpr int kGameShells = kRowShapes - kFlatShapes - 1;

constexpr bool isShell(RowShape shape) { return shape >= RowShape::Cartridge; }
constexpr bool isGameBox(RowShape shape) {
    return shape == RowShape::Case || shape == RowShape::CaseBand || shape == RowShape::CaseSquare;
}

// Its text in the settings and in HOME's menu; no key, the same everywhere.
struct RowShapeName { const char* key; const char* name; };
constexpr RowShapeName rowShapeName(RowShape shape) {
    switch (shape) {
    case RowShape::Tall:      return {"game.tile_tall", "Tall"};
    case RowShape::Wide:      return {"game.tile_wide", "Wide"};
    case RowShape::Cartridge: return {"game.tile_cartridge", "Cartridge"};
    case RowShape::CardDs:    return {"", "DS"};
    case RowShape::Card3ds:   return {"", "3DS"};
    case RowShape::Case:      return {"game.tile_box", "Box"};
    case RowShape::CaseBand:  return {"game.tile_box_band", "Box with band"};
    case RowShape::CaseSquare: return {"game.tile_box_square", "Square box"};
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

// Its name among the shells.
constexpr RowShapeName shellName(RowShape shell) {
    return shell == RowShape::Cartridge ? RowShapeName{"", "Switch"} : rowShapeName(shell);
}

// The art each shape loads (Mixed: that of each game's own).
constexpr RowShape artShapeOf(RowShape shape) {
    switch (shape) {
    case RowShape::Case:
    case RowShape::CaseBand:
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
    case RowShape::Cartridge: return {232.f, 330.f, 1.16f, 0.90f, 0.82f, 258.f, 186.f};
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
constexpr int kFolderShells = 10;
constexpr RowShape folderShell(int choice) {
    if (choice == kFolderShells - 1) return RowShape::Disc; // (the boxes for a tall cover are not among them)
    return choice > 0 && choice < kFolderShells ? kRowShapeOrder[kFlatShapes + choice - 1] : RowShape::Square;
}
constexpr RowShapeName folderShellName(int choice) {
    const RowShape shell = folderShell(choice);
    return isShell(shell) ? shellName(shell) : RowShapeName{"folder.case_no_border", "None"};
}
// How much taller than wide they are there: a cartridge has to be shorter than
// on the row, or its art would be tiny.
constexpr float folderShellAspect(RowShape shell) {
    if (shell == RowShape::Cartridge) return 1.24f;
    if (shell == RowShape::CardDs || shell == RowShape::Card3ds) return 1.1f;
    const RowTile tile = rowTile(shell);
    return tile.height / tile.width;
}

// HOME's three views, each with its own "My order" and its own hidden software.
enum class HomeView : unsigned { Grid, Row, Cartridges };
inline constexpr unsigned kEveryHomeView = 0b111;
inline constexpr unsigned homeViewBit(HomeView view) { return 1u << static_cast<unsigned>(view); }

// The cells a game takes on the shelves, by the shell it has.
struct ShellCells { int columns, rows; };
constexpr ShellCells shellCells(RowShape shell) {
    const float aspect = folderShellAspect(shell);
    return aspect > 1.4f ? ShellCells{1, 2} : aspect < 0.7f ? ShellCells{2, 1} : ShellCells{1, 1};
}

constexpr float kCartridgeTurn = 0.59f; // 34 degrees, looking at the focused one
constexpr float kCartridgeDepth = 0.12f; // of its width
constexpr float shellDepth(RowShape shell) { return shell == RowShape::Disc ? 0.03f : kCartridgeDepth; }
