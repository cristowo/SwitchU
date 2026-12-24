#pragma once

#include "SettingsScreen.hpp"
#include "core/WidgetStore.hpp"

namespace settings::widgets {

struct SettingWidgetContext {
    nxui::Font* font = nullptr;
    nxui::Font* smallFont = nullptr;
    nxui::Font* iconFont = nullptr; // Material Icons (checkbox rows)
    const nxui::Theme* theme = nullptr;
    float time = 0.f; // drives the loading cube / spinner
};

// `text` cut with "..." to fit. Remembers the answer: measuring a long name
// letter by letter on every frame costs milliseconds.
std::string fitTextToWidth(nxui::Font* font, const std::string& text, float scale, float maxWidth);

// The face a tile of this size shows: 0 square (icon), 1 wide (hero + logo),
// 2 tall (poster).
int tileFace(switchu::widgets::WidgetSize size);

// Tile sizes to choose from, as chips in one row grouped by shape, across the
// top 76 px of `area`. `current`: the one in use (-1: none). `chips` gets where
// each was drawn, for the touch screen.
void drawTileSizeChips(nxui::Renderer& ren, const nxui::Rect& area,
                       const std::vector<switchu::widgets::WidgetSize>& sizes, int hovered, int current,
                       bool focused, const nxui::Theme& theme, nxui::Font* font, float opacity,
                       std::vector<nxui::Rect>& chips);

// Immediate mode: draws one row (its card plus content) straight from its item
// every frame. Nothing is retained, so tabs can swap in fresh items at any time
// without a rebuild. Action rows write their button rects back into
// item.primaryHit/secondaryHit.
void drawSettingItem(nxui::Renderer& ren, SettingsScreen::SettingItem& item,
                     const nxui::Rect& card, const SettingWidgetContext& ctx,
                     float opacity, bool selected);

}
