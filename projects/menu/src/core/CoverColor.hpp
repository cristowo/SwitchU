#pragma once

#include "widgets/FolderPalette.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace switchu {

// The main colour of a picture (RGBA8), as a folder's free colour; -1 when it
// has none (nothing but greys, or nothing at all). It looks at some 48x48
// points: a few microseconds, on the worker that has just decoded it.
inline int coverColor(const std::uint8_t* rgba, int width, int height) {
    namespace f = switchu::folders;
    if (!rgba || width <= 0 || height <= 0) return -1;
    constexpr int kHues = 18;
    struct Bin { float weight = 0.f, r = 0.f, g = 0.f, b = 0.f; };
    std::array<Bin, kHues> bins{};
    const int stepX = std::max(1, width / 48), stepY = std::max(1, height / 48);
    int seen = 0;
    for (int y = stepY / 2; y < height; y += stepY)
        for (int x = stepX / 2; x < width; x += stepX) {
            const std::uint8_t* p = rgba + (static_cast<std::size_t>(y) * width + x) * 4;
            if (p[3] < 128) continue;
            ++seen;
            const nxui::Color c{p[0] / 255.f, p[1] / 255.f, p[2] / 255.f, 1.f};
            float h, s, v;
            f::colorToHsv(c, h, s, v);
            if (s < 0.18f || v < 0.12f) continue; // grey to the eye
            const float weight = s * v;
            Bin& bin = bins[static_cast<std::size_t>(h * kHues) % kHues];
            bin.weight += weight;
            bin.r += c.r * weight; bin.g += c.g * weight; bin.b += c.b * weight;
        }
    // A hue on the border of two bins counts whole: each with its neighbours.
    const auto around = [&](int i, float Bin::*part) {
        return bins[(i + kHues - 1) % kHues].*part * 0.5f + bins[i].*part + bins[(i + 1) % kHues].*part * 0.5f;
    };
    int best = 0;
    for (int i = 1; i < kHues; ++i)
        if (around(i, &Bin::weight) > around(best, &Bin::weight)) best = i;
    const float weight = around(best, &Bin::weight);
    if (seen == 0 || weight < static_cast<float>(seen) * 0.012f) return -1;
    float h, s, v;
    f::colorToHsv({around(best, &Bin::r) / weight, around(best, &Bin::g) / weight,
                   around(best, &Bin::b) / weight, 1.f}, h, s, v);
    // Plastic: neither black nor a glare.
    return f::packCustomColor(f::hsvToColor(h, std::clamp(s, 0.35f, 0.85f), std::clamp(v, 0.42f, 0.86f)));
}

// The two main colours of a cover: its pixels sampled into coarse bins, the
// most weighty bin first (colourful ones weigh more than greys), then the
// weightiest one clearly unlike it. One pass over a few hundred pixels.
inline void coverColours(const std::uint8_t* rgba, std::size_t pixels, nxui::Color& first,
                  nxui::Color& second) {
    struct Bin { float r = 0, g = 0, b = 0, weight = 0; int count = 0; };
    Bin bins[64];
    const std::size_t step = std::max<std::size_t>(1, pixels / 256);
    for (std::size_t i = 0; i < pixels; i += step) {
        const float r = rgba[i * 4] / 255.f, g = rgba[i * 4 + 1] / 255.f, b = rgba[i * 4 + 2] / 255.f;
        const float hi = std::max({r, g, b}), lo = std::min({r, g, b});
        float weight = 0.3f + (hi > 0.f ? (hi - lo) / hi : 0.f);
        if (hi < 0.08f || lo > 0.92f) weight *= 0.3f; // near black or white
        auto& bin = bins[(static_cast<int>(r * 3.99f) << 4) | (static_cast<int>(g * 3.99f) << 2) |
                         static_cast<int>(b * 3.99f)];
        bin.r += r; bin.g += g; bin.b += b; bin.weight += weight; ++bin.count;
    }
    const auto colour = [](const Bin& bin) {
        return nxui::Color(bin.r / bin.count, bin.g / bin.count, bin.b / bin.count, 1.f);
    };
    int best = -1, next = -1;
    for (int i = 0; i < 64; ++i)
        if (bins[i].count && (best < 0 || bins[i].weight > bins[best].weight)) best = i;
    if (best < 0) return;
    first = colour(bins[best]);
    for (int i = 0; i < 64; ++i) {
        if (!bins[i].count || i == best) continue;
        const nxui::Color c = colour(bins[i]);
        const float apart = std::fabs(c.r - first.r) + std::fabs(c.g - first.g) + std::fabs(c.b - first.b);
        if (apart > 0.35f && (next < 0 || bins[i].weight > bins[next].weight)) next = i;
    }
    second = next >= 0 ? colour(bins[next])
                       : nxui::Color(first.r * 0.5f, first.g * 0.5f, first.b * 0.5f, 1.f);
}

} // namespace switchu
