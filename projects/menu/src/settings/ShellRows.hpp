#pragma once

#include "TabbedOverlayScreen.hpp"
#include "core/AppLayoutMode.hpp"
#include <functional>
#include <string>
#include <utility>
#include <vector>

// The rows that choose a cartridge (or card, or box) and its colour: for the
// whole one-row view, in Customize, and for one game, in its options.
namespace settings::shells {

using Tab = TabbedOverlayScreen::Tab;
using Item = TabbedOverlayScreen::SettingItem;

// One shell with its art: a picture or, without it, a colour. `turn` as in
// nxui::Tilt.
void drawShell(nxui::Renderer& ren, const nxui::Rect& body, float turn, RowShape shell, const nxui::Color& base,
               const nxui::Color& art, const nxui::Texture* cover, float opacity);

using DrawShape = std::function<void(nxui::Renderer&, const nxui::Rect&, RowShape, bool on, const nxui::Theme&,
                                     float opacity)>;
// Shapes as big pictures, so many in a line, of which one is chosen.
Item shapeCards(std::string label, std::string description, std::vector<RowShape> shapes, int columns,
                RowShape chosen, std::function<void(RowShape)> choose, DrawShape draw);
void syncShapeCards(Item& cards, const std::vector<RowShape>& shapes, RowShape chosen);

// A selector (`first`, the folders' colours, a free one) and, for the free one,
// its three sliders. `get` is the choice now; what it returns goes in the tab's
// onUpdate, and hides them all or shows them.
using ColorChoices = std::vector<std::pair<int, std::string>>;
using SyncColor = std::function<void(Tab&, bool hidden)>;
SyncColor addColorRows(Tab& tab, std::string label, std::string description, const ColorChoices& first,
                       std::function<int()> get, std::function<void(int)> set);
// What a shell can be besides a colour: its own, the cover's, the others'.
ColorChoices shellColorChoices(bool ofOneGame);
// Those choices and, after them, the colours with a name: the folders', two more
// and, last, a vivid one of each of the folders' but the grey.
constexpr int kVividColors = 7;
ColorChoices withNamedColors(ColorChoices first);

// Which of HOME's views a game or a widget is in, ticked. `hidden`: the ones it
// is out of (homeViewBit); `row`: whether the one-row view can show it.
Item homeViewsRow(std::string description, unsigned hidden, bool row, std::function<void(unsigned)> change);

} // namespace settings::shells
