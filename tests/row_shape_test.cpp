#include "core/AppLayoutMode.hpp"
#include <nxui/core/Tilt.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <initializer_list>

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
    for (const RowShape shape : {RowShape::Square, RowShape::Tall, RowShape::Wide, RowShape::Cartridge}) {
        const RowTile t = rowTile(shape);
        const bool cart = shape == RowShape::Cartridge;
        const auto size = [&](float scale, float turn, float& left, float& right) {
            reach(t.width * scale, t.height * scale, turn,
                  cart ? t.width * scale * kCartridgeDepth : 0.f, left, right);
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
    }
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
