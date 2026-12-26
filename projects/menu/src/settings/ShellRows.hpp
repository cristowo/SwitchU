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

// The whole name of one ("Switch · Red band"), and only which version of
// it that is.
std::string shapeName(RowShape shape);
std::string versionName(RowShape version);
std::string folderShellName(int choice); // of the games in an open case
// Those of kRowShapeOrder that a list has: of the versions of one only
// one, `now` if it is one of them.
std::vector<RowShape> listed(int from, int to, RowShape now);

// One shell with its art: a picture or, without it, a colour. `turn` as in
// nxui::Tilt.
void drawShell(nxui::Renderer& ren, const nxui::Rect& body, float turn, RowShape shell, const nxui::Color& base,
               const nxui::Color& art, const nxui::Texture* cover, float opacity, float shine = 0.f);

// Where it goes, as large as it fits.
nxui::Rect shellIn(const nxui::Rect& area, RowShape shell);

using DrawShape = std::function<void(nxui::Renderer&, const nxui::Rect&, RowShape, bool on, const nxui::Theme&,
                                     float opacity)>;
// Shapes as big pictures, so many in a line, of which one is chosen.
Item shapeCards(std::string label, std::string description, std::vector<RowShape> shapes, int columns,
                RowShape chosen, std::function<void(RowShape)> choose, DrawShape draw);
void syncShapeCards(Item& cards, const std::vector<RowShape>& shapes, RowShape chosen);

// A colour, which opens the palette: `ask` is what it is to choose, without its
// value, which `get` gives. What it returns goes in the tab's onUpdate, and hides
// the row or shows it.
using ColorChoices = ColorPalette::Choices;
using SyncColor = std::function<void(Tab&, bool hidden)>;
SyncColor addColorRow(Tab& tab, TabbedOverlayScreen& screen, std::string description, ColorPalette::Request ask,
                      std::function<int()> get);
// What a shell can be besides a colour: its own, the cover's, the others'.
ColorChoices shellColorChoices(bool ofOneGame);

// Which of HOME's views a game or a widget is in, ticked. `hidden`: the ones it
// is out of (homeViewBit); `row`: whether the one-row view can show it.
Item homeViewsRow(std::string description, unsigned hidden, bool row, std::function<void(unsigned)> change);

// HOME's groups, and whether it is in each: a section with a switch for each one,
// nothing without groups.
struct GroupTick { std::string name; bool in = false; };
void addGroupRows(Tab& tab, const std::vector<GroupTick>& groups, std::function<void(int group, bool in)> change);

} // namespace settings::shells
