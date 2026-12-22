#pragma once
// Where the side buttons go in the one-row view: in the top bar or in their
// own row under it. Pure, so HOME, the preview in Settings and the host test
// (tests/strip_layout_test.cpp) all use the same places.

#include <algorithm>

namespace switchu::sidebar {

enum class StripRow { Below = 0, TopBar = 1 };
enum class StripAlign { Edges = 0, Middle = 1, Center = 2 };

// The top bar's pieces, all 70 px: [profile][music] .. [clock] .. [Wi-Fi][battery].
inline constexpr float kBarMargin = 20.f; // ui::kMargin
inline constexpr float kBarTile = 70.f;
inline constexpr float kBarGap = 12.f;
inline constexpr float kBarClockW = 150.f;

struct StripSetup {
    StripRow row = StripRow::Below;
    StripAlign align = StripAlign::Edges;
    float canvasW = 1280.f;
    bool portrait = false;
    bool rotateButton = false; // sits left of the clock
    int left = 3;
    int right = 3;
    // Where the bar's pieces leave off on each side.
    float leftEnd() const { return kBarMargin + 2.f * kBarTile + kBarGap; }
    float clockX() const {
        return (canvasW - kBarClockW) * 0.5f - (rotateButton ? kBarTile + kBarGap : 0.f);
    }
    float clockEnd() const { return (canvasW + kBarClockW) * 0.5f; }
    float rightStart() const { return canvasW - leftEnd(); }
};

struct StripPlace {
    bool inBar = false;
    float size = kBarTile;
    float gap = 10.f;
    float y = 98.f;
    float leftX = 0.f;  // first button of each side
    float rightX = 0.f;
};

inline StripPlace placeStrip(const StripSetup& s) {
    StripPlace p;
    const auto width = [&p](int n) { return n * p.size + std::max(0, n - 1) * p.gap; };
    // Each side stays inside [from, to].
    const auto align = [&](float leftFrom, float leftTo, float rightFrom, float rightTo) {
        const float lw = width(s.left), rw = width(s.right);
        p.leftX = s.align == StripAlign::Edges ? leftFrom
            : s.align == StripAlign::Center ? leftTo - lw : (leftFrom + leftTo - lw) * 0.5f;
        p.rightX = s.align == StripAlign::Edges ? rightTo - rw
            : s.align == StripAlign::Center ? rightFrom : (rightFrom + rightTo - rw) * 0.5f;
    };

    if (s.row == StripRow::TopBar) {
        // The bar's own size and gap. With five a side the gap closes, the same
        // everywhere; only when that is not enough do the buttons shrink.
        constexpr float kMinGap = 6.f, kMinSize = 48.f;
        p.gap = kBarGap;
        const float room[2] = {s.clockX() - s.leftEnd(), s.rightStart() - s.clockEnd()};
        const int count[2] = {s.left, s.right};
        for (int i = 0; i < 2; ++i)
            p.gap = std::min(p.gap, (room[i] - count[i] * kBarTile) / (count[i] + 1));
        p.gap = std::max(p.gap, kMinGap);
        for (int i = 0; i < 2; ++i)
            if (count[i] > 0)
                p.size = std::min(p.size, (room[i] - (count[i] + 1) * p.gap) / count[i]);
        if (p.size >= kMinSize) {
            p.inBar = true;
            p.y = kBarMargin + (kBarTile - p.size) * 0.5f;
            align(s.leftEnd() + p.gap, s.clockX() - p.gap,
                  s.clockEnd() + p.gap, s.rightStart() - p.gap);
            return p;
        }
        p = {}; // held upright there is no room: under the bar
    }

    // Upright 5 + 5 must fit 720.
    p.size = s.portrait ? 56.f : kBarTile;
    const float mid = s.canvasW * 0.5f;
    if (s.align == StripAlign::Center) {
        // One line, centred whole: 3 + 5 is as even on screen as 4 + 4.
        const float lw = width(s.left);
        p.leftX = mid - (lw + p.gap + width(s.right)) * 0.5f;
        p.rightX = p.leftX + lw + p.gap;
        return p;
    }
    align(kBarMargin, mid - p.gap * 0.5f, mid + p.gap * 0.5f, s.canvasW - kBarMargin);
    return p;
}

} // namespace switchu::sidebar
