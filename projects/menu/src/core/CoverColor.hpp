#pragma once

#include "widgets/FolderPalette.hpp"
#include <array>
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

} // namespace switchu
