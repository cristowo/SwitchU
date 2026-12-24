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
    Cartridge, // the square icon on a game cartridge, turned at the sides
};

// The art each shape loads: a cartridge wears the icon.
constexpr RowShape artShapeOf(RowShape shape) {
    return shape == RowShape::Cartridge ? RowShape::Square : shape;
}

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
    case RowShape::Square: break;
    }
    return {196.f, 196.f, 1.18f, 0.92f, 0.86f, 236.f, 178.f};
}

constexpr float kCartridgeTurn = 0.59f; // 34 degrees, looking at the focused one
constexpr float kCartridgeDepth = 0.12f; // of its width
