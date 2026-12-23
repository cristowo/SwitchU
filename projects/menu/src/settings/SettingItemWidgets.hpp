#pragma once

#include "SettingsScreen.hpp"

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

// Immediate mode: draws one row (its card plus content) straight from its item
// every frame. Nothing is retained, so tabs can swap in fresh items at any time
// without a rebuild. Action rows write their button rects back into
// item.primaryHit/secondaryHit.
void drawSettingItem(nxui::Renderer& ren, SettingsScreen::SettingItem& item,
                     const nxui::Rect& card, const SettingWidgetContext& ctx,
                     float opacity, bool selected);

}
