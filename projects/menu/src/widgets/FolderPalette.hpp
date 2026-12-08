#pragma once

#include <nxui/core/Types.hpp>
#include <algorithm>
#include <cmath>

namespace switchu::folders {

constexpr int kFolderColorCount = 8;
// ponytail: a free colour rides in the same int as the preset index
// (flag bit + 0xRRGGBB), so model, icons, composites and folders.json carry
// it unchanged. Split into its own field if colours ever need alpha.
constexpr int kCustomColorFlag = 1 << 24;

inline bool isCustomColor(int index) { return (index & kCustomColorFlag) != 0; }

inline int packCustomColor(const nxui::Color& c) {
    auto ch = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
    return kCustomColorFlag | (ch(c.r) << 16) | (ch(c.g) << 8) | ch(c.b);
}

// Folder colour from folders.json: a preset 0..7 or a packed custom colour.
inline int sanitizeColorIndex(int index) {
    if (isCustomColor(index))
        return index & (kCustomColorFlag | 0xFFFFFF);
    return std::clamp(index, 0, kFolderColorCount - 1);
}

// Shared by the folder icon, the folder options screen and the page indicator.
inline nxui::Color colorForIndex(int index) {
    if (isCustomColor(index))
        return {((index >> 16) & 0xFF) / 255.f, ((index >> 8) & 0xFF) / 255.f,
                (index & 0xFF) / 255.f, 1.f};
    static const nxui::Color kColors[] = {
        {0.22f, 0.68f, 0.86f, 1.f}, // light blue
        {0.28f, 0.82f, 0.31f, 1.f}, // green
        {0.98f, 0.77f, 0.12f, 1.f}, // yellow
        {1.00f, 0.49f, 0.13f, 1.f}, // orange
        {0.93f, 0.28f, 0.30f, 1.f}, // red
        {0.94f, 0.30f, 0.64f, 1.f}, // pink
        {0.57f, 0.29f, 0.88f, 1.f}, // purple
        {0.38f, 0.40f, 0.43f, 1.f}, // grey
    };
    return kColors[std::clamp(index, 0, kFolderColorCount - 1)];
}

// h, s, v in 0..1.
inline nxui::Color hsvToColor(float h, float s, float v) {
    h = (h - std::floor(h)) * 6.f;
    const int i = static_cast<int>(h) % 6;
    const float f = h - std::floor(h);
    const float p = v * (1.f - s), q = v * (1.f - s * f), t = v * (1.f - s * (1.f - f));
    switch (i) {
        case 0: return {v, t, p, 1.f};
        case 1: return {q, v, p, 1.f};
        case 2: return {p, v, t, 1.f};
        case 3: return {p, q, v, 1.f};
        case 4: return {t, p, v, 1.f};
        default: return {v, p, q, 1.f};
    }
}

inline void colorToHsv(const nxui::Color& c, float& h, float& s, float& v) {
    const float mx = std::max({c.r, c.g, c.b});
    const float mn = std::min({c.r, c.g, c.b});
    const float d = mx - mn;
    v = mx;
    s = mx > 0.f ? d / mx : 0.f;
    if (d <= 0.f) { h = 0.f; return; }
    if (mx == c.r)      h = (c.g - c.b) / d;
    else if (mx == c.g) h = 2.f + (c.b - c.r) / d;
    else                h = 4.f + (c.r - c.g) / d;
    h /= 6.f;
    if (h < 0.f) h += 1.f;
}

} // namespace switchu::folders
