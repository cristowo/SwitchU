#include "sidebar/StripLayout.hpp"

#include <cassert>
#include <cmath>

using namespace switchu::sidebar;

static bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

int main() {
    // As it always was: under the bar, against the edges.
    StripSetup today;
    today.left = 4; today.right = 5;
    StripPlace p = placeStrip(today);
    assert(!p.inBar && near(p.size, 70.f) && near(p.y, 98.f) && near(p.leftX, 20.f));
    assert(near(p.rightX + 5 * 70.f + 4 * 10.f, 1260.f));

    for (const bool portrait : {false, true})
    for (const bool rotate : {false, true})
    for (const auto row : {StripRow::Below, StripRow::TopBar})
    for (const auto align : {StripAlign::Edges, StripAlign::Middle, StripAlign::Center})
    for (int left = 1; left <= 5; ++left)
    for (int right = 1; right <= 5; ++right) {
        const StripSetup s{row, align, portrait ? 720.f : 1280.f, portrait, rotate, left, right};
        p = placeStrip(s);
        const float leftEnd = p.leftX + left * p.size + (left - 1) * p.gap;
        const float rightEnd = p.rightX + right * p.size + (right - 1) * p.gap;
        assert(p.size >= 48.f && p.size <= 70.f && p.gap >= 6.f - 0.01f && p.gap <= 12.f);
        // Never over each other, off the screen or over the bar's pieces.
        assert(leftEnd <= p.rightX && p.leftX >= 20.f - 0.01f
               && rightEnd <= s.canvasW - 20.f + 0.01f);
        if (p.inBar) {
            assert(row == StripRow::TopBar && p.y >= 20.f && p.y + p.size <= 90.f);
            assert(p.leftX >= p.cornerW() + p.gap - 0.01f && leftEnd <= s.clockX() - p.gap + 0.01f);
            assert(p.rightX >= s.clockEnd() + p.gap - 0.01f
                   && rightEnd <= s.canvasW - p.cornerW() - p.gap + 0.01f);
            assert(near(p.barGap, p.gap) && p.barEdge >= 12.f && p.barEdge <= 20.f);
        } else {
            assert(p.y >= 98.f); // clear of the bar
            assert(near(p.barEdge, 20.f) && near(p.barGap, 12.f)); // which stays as it was
        }
        if (row == StripRow::TopBar && !portrait) {
            assert(p.inBar); // lying down it always fits
            if (!rotate) {
                assert(near(p.size, 70.f)); // five a side at full size
                // Up to four nothing moves; with five the corners go out.
                const bool five = left == 5 || right == 5;
                assert(near(p.barEdge, five ? 12.f : 20.f) && near(p.gap, five ? 9.f : 12.f));
            }
        }
        // As many on each side: one half mirrors the other.
        if (left == right && !(p.inBar && rotate)) assert(near(p.leftX, s.canvasW - rightEnd));
        if (portrait && left >= 3) assert(!p.inBar);
        if (align == StripAlign::Center && !p.inBar) // one line, in the middle of the screen
            assert(near(p.rightX - leftEnd, p.gap) && near(p.leftX, s.canvasW - rightEnd));
    }
    return 0;
}
