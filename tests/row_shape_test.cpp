#include "core/AppLayoutMode.hpp"
#include "core/WidgetStore.hpp"
#include "widgets/FolderStyleDraw.hpp"
#include <nxui/core/SolidContour.hpp>
#include <nxui/core/Tilt.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <initializer_list>
#include <tuple>

// What a tile of that width covers from its middle, to the left and right:
// turned, with its thickness behind it.
static void reach(float width, float height, float turn, float depth, float& left, float& right) {
    const nxui::Tilt tilt({0.f, 0.f}, {turn, 0.f});
    left = right = 0.f;
    for (const float x : {-width * 0.5f, width * 0.5f})
        for (const float y : {0.f, height * 0.5f})
            for (const float z : {0.f, -depth}) {
                const auto p = tilt.project(x, y, z);
                left = std::max(left, -p.x);
                right = std::max(right, p.x);
            }
}

// The one-row view: no shape lets a tile touch the next one, at rest.
int main() {
    for (int i = 0; i < kRowShapes; ++i) {
        const auto shape = static_cast<RowShape>(i);
        const RowTile t = rowTile(shape);
        const bool cart = isShell(shape);
        const auto size = [&](float scale, float turn, float& left, float& right) {
            reach(t.width * scale, t.height * scale, turn,
                  cart ? t.width * scale * shellDepth(shape) : 0.f, left, right);
        };
        const float turn = cart ? kCartridgeTurn : 0.f; // the ones at the right look left
        float fl, fr, nl, nr, al, ar;
        size(t.scaleFocus, 0.f, fl, fr);
        size(t.scaleNear, -turn, nl, nr);
        size(t.scaleFar, -turn, al, ar);
        assert(t.stepFocus - fr - nl >= 12.f);
        assert(t.stepSide - nr - al >= 3.f);
        // The third tile of each side still shows at the edge of a 1280 canvas.
        assert(t.stepFocus + t.stepSide - al < 640.f);
        // And the left side is the right one in a mirror.
        float ml, mr;
        size(t.scaleNear, turn, ml, mr);
        assert(std::fabs(ml - nr) < 0.01f && std::fabs(mr - nl) < 0.01f);
        // The focused one fits between the clock and the title (100..592).
        assert(t.height * t.scaleFocus <= 492.f);
    }
    // On the shelves each takes the cells its shape fills best, out of
    // sizes a tile can have (they are demoted and packed as those).
    for (int i = kFirstShell; i < kRowShapes; ++i) {
        const RowShape shell = kRowShapeOrder[i];
        const ShellCells cells = shellCells(shell);
        assert(switchu::widgets::isGameTileSize(cells.columns, cells.rows));
        const auto width = [&](ShellCells c) { // of 150 px cells, 20 apart
            return std::min(c.columns * 170.f - 20.f, (c.rows * 166.f - 16.f) / folderShellAspect(shell));
        };
        assert(width(cells) >= 120.f);
        assert(cells.columns * cells.rows == 1 || width(cells) > width({1, 1}) * 1.4f);
        assert((cells.columns == 2) == (shell == RowShape::Gba || shell == RowShape::N64));
        assert((cells.rows == 2) == (shell == RowShape::Case || shell == RowShape::CaseBand));
    }
    // The card case of a folder takes the shape of its tile, in two equal halves
    // that never hold more than what is loaded; closed, it is one of them.
    for (const auto [w, h, columns, rows, large] : {
             std::array{196.f, 196.f, 3.f, 2.f, 0.f}, {390.f, 185.f, 6.f, 2.f, 0.f},
             {800.f, 390.f, 6.f, 3.f, 1.f}, {390.f, 595.f, 3.f, 4.f, 1.f}, {262.f, 384.f, 3.f, 4.f, 0.f},
             {244.f, 268.f, 3.f, 2.f, 0.f}, {390.f, 390.f, 4.f, 4.f, 1.f}}) {
        const auto slots = switchu::folders::caseSlots(w, h, large != 0.f);
        assert(slots.columns == columns && slots.rows == rows);
        assert(slots.closed == (columns * rows == 6.f));
        assert(slots.closed || (slots.standing ? slots.rows : slots.columns) % 2 == 0);
        assert(slots.columns * slots.rows <= switchu::folders::kFolderPeekMax);
    }
    // The borders of the games in an open folder: none, or a shell for an icon.
    assert(folderShell(0) == RowShape::Square && folderShell(1) == RowShape::Cartridge
           && folderShell(3) == RowShape::Card3ds && folderShell(7) == RowShape::N64 && folderShell(8) == RowShape::CaseSquare
           && folderShell(9) == RowShape::Disc
           && folderShell(10) == RowShape::CardSwitch && folderShell(kFolderShells - 1) == RowShape::CardSwitchTint
           && folderShell(kFolderShells) == RowShape::Square);
    for (int i = 0; i < kFolderShells; ++i) assert(kFolderShellShown[folderShellPlace(i)] == i); // each is shown
    // Every shape is once in the order they are gone through; each its own, before the shells.
    assert(kRowShapeOrder[kFirstShell - 1] == RowShape::Mixed);
    for (int i = 0; i < kRowShapes; ++i)
        assert(std::count(kRowShapeOrder, kRowShapeOrder + kRowShapes, static_cast<RowShape>(i)) == 1);
    // On the row where each game has its own, none is larger than the steps allow.
    for (int i = 0; i < kGameShells; ++i) {
        const RowTile own = mixedTile(kRowShapeOrder[kFirstShell + i]), row = rowTile(RowShape::Mixed);
        assert(own.width <= row.width && own.height * own.scaleFocus <= 492.f && own.stepSide == row.stepSide);
    }
    // Contours: closed, clockwise, with the area they should have. A square, one
    // with a tab, one with a corner cut in a step.
    using nxui::Silhouette;
    const std::initializer_list<Silhouette::Corner> tabbed{
        {{0.f, 0.f}, 10.f}, {{107.f, 0.f}, 3.5f}, {{107.f, 18.f}, 3.5f}, {{100.f, 18.f}},
        {{100.f, 110.f}, 10.f}, {{0.f, 110.f}, 10.f}};
    const std::initializer_list<Silhouette::Corner> stepped{
        {{0.f, 0.f}}, {{90.f, 0.f}}, {{90.f, 7.f}}, {{100.f, 7.f}}, {{100.f, 110.f}}, {{0.f, 110.f}}};
    for (const auto& [shape, expected, widest] : {
             std::tuple{Silhouette({0.f, 0.f, 100.f, 110.f}, 10.f), 10914.f, 100.f},
             std::tuple{Silhouette(tabbed), 11056.f, 107.f}, std::tuple{Silhouette(stepped), 10930.f, 100.f}}) {
        float area = 0.f, right = 0.f;
        for (std::size_t i = 0; i < shape.size(); ++i) {
            const auto &a = shape[i].at, &b = shape[i + 1].at;
            area += (a.x * b.y - b.x * a.y) * 0.5f;
            right = std::max(right, a.x);
        }
        assert(std::fabs(area - expected) < 12.f && std::fabs(right - widest) < 0.01f);
        assert(shape.plain() == (expected == 10914.f));
    }
    // Turned, the contour on the screen holds the front, the back and nothing
    // more, and keeps the step of the tab.
    for (const auto& shape : {Silhouette({0.f, 0.f, 100.f, 110.f}, 10.f), Silhouette(tabbed),
                              Silhouette::circle({50.f, 55.f}, 50.f)}) {
        for (const nxui::Vec2 angles : {nxui::Vec2{0.02f, 0.f}, {0.32f, 0.f}, {-0.6f, 0.3f}, {1.2f, -0.6f}}) {
            const nxui::Tilt tilt({50.f, 55.f}, angles);
            const Silhouette around = nxui::solidContour(tilt, shape, 12.f);
            assert(around.size() >= 8 && around.size() <= Silhouette::kMost && !around.plain());
            float area = 0.f, left = 1e9f, right = -1e9f;
            for (std::size_t i = 0; i < around.size(); ++i) {
                const auto &a = around[i].at, &b = around[i + 1].at;
                area += (a.x * b.y - b.x * a.y) * 0.5f;
                left = std::min(left, a.x);
                right = std::max(right, a.x);
            }
            float low = 1e9f, high = -1e9f;
            for (std::size_t i = 0; i < shape.size(); ++i)
                for (const float z : {0.f, -12.f}) {
                    const auto p = tilt.project(shape[i].at.x, shape[i].at.y, z);
                    low = std::min(low, p.x);
                    high = std::max(high, p.x);
                    // inside it, or on it: the sides all have it at their left
                    int turns = 0;
                    for (std::size_t j = 0; j < around.size(); ++j) {
                        const nxui::Vec2 a = around[j].at - nxui::Vec2{p.x, p.y}, b = around[j + 1].at - nxui::Vec2{p.x, p.y};
                        const nxui::Vec2 way = b - a;
                        const float t = std::clamp(-(a.x * way.x + a.y * way.y) / (way.x * way.x + way.y * way.y), 0.f, 1.f);
                        if (std::hypot(a.x + way.x * t, a.y + way.y * t) < 0.6f) { turns = 1; break; }
                        if ((a.y <= 0.f) != (b.y <= 0.f) && a.x - a.y * way.x / way.y > 0.f) turns += b.y > a.y ? 1 : -1;
                    }
                    assert(turns != 0);
                }
            assert(area > 0.f && std::fabs(left - low) < 0.5f && std::fabs(right - high) < 0.5f);
        }
    }
    // Several plates (a record half out of its sleeve): one contour around them all.
    {
        const nxui::Plate plates[] = {{Silhouette({0.f, 0.f, 100.f, 100.f}, 4.f), 0.f, 8.f},
                                      {Silhouette::circle({100.f, 50.f}, 46.f), -3.f, 2.f}};
        for (const nxui::Vec2 angles : {nxui::Vec2{0.32f, 0.f}, {-0.32f, 0.f}, {-0.6f, 0.3f}}) {
            const nxui::Tilt tilt({50.f, 50.f}, angles);
            const Silhouette around = nxui::solidContour(tilt, plates, 2);
            float left = 1e9f, right = -1e9f, low = 1e9f, high = -1e9f;
            for (std::size_t i = 0; i < around.size(); ++i) {
                left = std::min(left, around[i].at.x);
                right = std::max(right, around[i].at.x);
            }
            for (const auto& plate : plates)
                for (std::size_t i = 0; i < plate.shape.size(); ++i)
                    for (const float z : {plate.top, plate.top - plate.depth}) {
                        const float x = tilt.project(plate.shape[i].at.x, plate.shape[i].at.y, z).x;
                        low = std::min(low, x);
                        high = std::max(high, x);
                    }
            assert(around.size() >= 8 && around.size() <= Silhouette::kMost);
            assert(std::fabs(left - low) < 0.6f && std::fabs(right - high) < 0.6f && high > 130.f * std::cos(angles.x) * 0.9f);
        }
    }
    // The art each one wears; the saved numbers do not move.
    assert(artShapeOf(RowShape::Case) == RowShape::Tall && artShapeOf(RowShape::CardDs) == RowShape::Square
           && artShapeOf(RowShape::Gba) == RowShape::Wide && artShapeOf(RowShape::Mixed) == RowShape::Mixed);
    assert(static_cast<int>(RowShape::Cartridge) == 3 && static_cast<int>(RowShape::Case) == 6
           && static_cast<int>(RowShape::Mixed) == 11 && static_cast<int>(RowShape::CaseSquare) == 13
           && static_cast<int>(RowShape::Disc) == 14 && static_cast<int>(RowShape::CardSwitch) == 15
           && static_cast<int>(RowShape::CardSwitchTint) == kRowShapes - 1);
    // The versions of one: together in the order, one of them in the lists.
    int listed = 0;
    for (int i = kFirstShell; i < kRowShapes; ++i) listed += listedShape(kRowShapeOrder[i]) == kRowShapeOrder[i];
    assert(listed == kGameShells - 3 - 2 - 1 && listedShape(RowShape::CardDs) == RowShape::Card3ds);
    for (const auto family : kShapeFamilies) {
        const auto* first = std::find(kRowShapeOrder, kRowShapeOrder + kRowShapes, family.front());
        assert(std::equal(family.begin(), family.end(), first));
        for (const RowShape version : family)
            assert(versionsOf(version).data() == family.data() && listedShape(version) == listedShape(family.front()));
    }
    assert(versionsOf(RowShape::Disc).empty() && listedShape(RowShape::Mixed) == RowShape::Mixed);
    assert(artShapeOf(RowShape::CardSwitchTall) == RowShape::Tall && artShapeOf(RowShape::CardSwitchTint) == RowShape::Square);
    // The wide art (460x215) fills its tile inside the 8 px frame.
    const RowTile wide = rowTile(RowShape::Wide);
    assert(std::fabs((wide.width - 16.f) / (wide.height - 16.f) - 460.f / 215.f) < 0.01f);
    const RowTile tall = rowTile(RowShape::Tall);
    assert(tall.height == tall.width * 1.5f);

    // Turned to look right, the left edge comes closer; to look up, the foot.
    const nxui::Tilt right({100.f, 50.f}, {0.5f, 0.f}), up({100.f, 50.f}, {0.f, 0.5f});
    assert(right.project(0.f, 50.f, 0.f).w < 1.f && right.project(200.f, 50.f, 0.f).w > 1.f);
    assert(up.project(100.f, 100.f, 0.f).w < 1.f && up.project(100.f, 0.f, 0.f).w > 1.f);
    // The middle stays where it was, and nothing goes behind the eye.
    const auto centre = right.project(100.f, 50.f, 0.f);
    assert(centre.x == 100.f && centre.y == 50.f && centre.w == 1.f);
    const nxui::Tilt most({0.f, 0.f}, {0.90f + kCartridgeTurn, 0.65f});
    for (const float x : {-190.f, 190.f})
        for (const float y : {-250.f, 250.f})
            assert(most.project(x, y, 0.f).w > 0.5f);
    return 0;
}
