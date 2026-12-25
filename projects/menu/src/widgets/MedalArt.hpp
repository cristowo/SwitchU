#pragma once
// The medals, by rank: told apart by their shape and their stars, not only by
// their colour. Bronze, a plain coin; silver, a rosette; gold, a sun with laurels.

#include "../core/PlayMedals.hpp"

#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace switchu::medals {

inline nxui::Color tierColor(Tier tier, float opacity = 1.f) {
    constexpr float kTiers[3][3] = {{0.84f, 0.54f, 0.30f}, {0.78f, 0.81f, 0.86f}, {1.00f, 0.80f, 0.27f}};
    const auto& c = kTiers[static_cast<std::size_t>(tier)];
    return {c[0], c[1], c[2], opacity};
}

// `half`: half its height; the gold's laurels reach 1.15 of it to the sides.
// Not earned, it is the same one with no colour.
inline void drawMedal(nxui::Renderer& ren, const nxui::Vec2& middle, float half, Tier tier, float opacity,
                      bool earned = true) {
    using nxui::Color;
    using nxui::Silhouette;
    using nxui::Vec2;
    const float a = opacity;
    const auto tone = [&](const Color& c, float light) { // < 1 darker, > 1 lighter
        const float grey = c.r * 0.35f + c.g * 0.50f + c.b * 0.15f;
        const auto one = [&](float v) {
            v = earned ? v : 0.30f + grey * 0.28f;
            const float lift = (light - 1.f) * (earned ? 1.f : 0.45f);
            return light <= 1.f ? v * light : v + (1.f - v) * lift;
        };
        return Color(one(c.r), one(c.g), one(c.b), a);
    };
    const auto fill = [&](const auto& points, const Color& top, const Color& bottom) {
        ren.drawSilhouette(Silhouette(points.data(), points.size()), top, bottom);
    };
    const Vec2 c{middle.x, middle.y - 0.24f * half};
    const float r = 0.76f * half;
    const Color metal = tierColor(tier);
    const bool small = half < 17.f; // a shape and one star is what fits

    static const Color kRibbons[3] = {{0.24f, 0.62f, 0.46f, 1.f}, {0.27f, 0.50f, 0.86f, 1.f}, {0.86f, 0.27f, 0.32f, 1.f}};
    const Color& ribbon = kRibbons[static_cast<std::size_t>(tier)];
    for (const float side : {-1.f, 1.f}) { // two tails, cut in a V
        const float out = side * 0.20f * half;
        const auto at = [&](float x, float y) { return Silhouette::Corner{{c.x + side * x * half + out * y, c.y + y * half}}; };
        std::array<Silhouette::Corner, 5> tail{at(0.02f, 0.3f), at(0.46f, 0.3f), at(0.46f, 1.16f), at(0.25f, 1.00f), at(0.04f, 1.24f)};
        if (side < 0.f) std::reverse(tail.begin(), tail.end());
        fill(tail, tone(ribbon, 0.75f), tone(ribbon, 1.f));
    }
    if (tier == Tier::Gold && !small)
        for (const float side : {-1.f, 1.f})
            for (int i = 0; i < 5; ++i) { // from the bottom to the top, smaller
                const float turn = 0.95f - 0.42f * static_cast<float>(i), size = (0.21f - 0.018f * static_cast<float>(i)) * half;
                const Vec2 leaf{c.x + side * std::cos(turn) * 0.96f * half, c.y + std::sin(turn) * 0.96f * half};
                const Vec2 along{side * std::sin(turn - 0.45f), -std::cos(turn - 0.45f)}, across{-along.y, along.x};
                std::array<Silhouette::Corner, 8> points;
                for (std::size_t k = 0; k < points.size(); ++k) {
                    const float round = 0.7853982f * static_cast<float>(k);
                    const float x = std::cos(round) * size, y = std::sin(round) * std::fabs(std::sin(round)) * size * 0.52f;
                    points[k].at = leaf + along * x + across * y;
                }
                fill(points, tone(metal, 1.1f), tone(metal, 0.80f));
            }

    // The rim: round, in waves or in rays.
    const int points = tier == Tier::Gold ? 28 : 40;
    std::array<Silhouette::Corner, 40> rim;
    for (int i = 0; i < points; ++i) {
        const float turn = 6.2831853f * static_cast<float>(i) / static_cast<float>(points) - 1.5707963f;
        const float reach = tier == Tier::Bronze ? 0.92f
            : tier == Tier::Silver ? 0.94f + 0.06f * std::cos(static_cast<float>(i) * 1.2566371f)
            : (i % 2 ? 0.84f : 1.f);
        rim[static_cast<std::size_t>(i)].at = {c.x + std::cos(turn) * r * reach, c.y + std::sin(turn) * r * reach};
    }
    ren.drawSilhouette(Silhouette(rim.data(), static_cast<std::size_t>(points)), tone(metal, 0.86f), tone(metal, 0.58f));
    ren.drawSilhouette(Silhouette::circle(c, r * 0.76f), tone(metal, 1.45f), tone(metal, 1.f));
    ren.drawSilhouette(Silhouette::circle(c, r * 0.67f), tone(metal, 0.94f), tone(metal, 0.80f));

    const auto star = [&](const Vec2& at, float size) {
        std::array<Silhouette::Corner, 10> tips;
        for (int k = 0; k < 10; ++k) {
            const float turn = 0.6283185f * static_cast<float>(k) - 1.5707963f, reach = k % 2 ? size * 0.45f : size;
            tips[static_cast<std::size_t>(k)].at = {at.x + std::cos(turn) * reach, at.y + std::sin(turn) * reach};
        }
        fill(tips, tone(metal, 1.85f), tone(metal, 1.65f));
    };
    if (tier == Tier::Bronze || small) {
        star({c.x, c.y + r * 0.03f}, r * 0.48f);
    } else if (tier == Tier::Silver) {
        for (const float side : {-1.f, 1.f}) star({c.x + side * r * 0.28f, c.y + r * 0.02f}, r * 0.30f);
    } else {
        star({c.x, c.y - r * 0.22f}, r * 0.31f);
        for (const float side : {-1.f, 1.f}) star({c.x + side * r * 0.29f, c.y + r * 0.23f}, r * 0.27f);
    }
}

// In a row of a list.
inline auto medalPicture(Tier tier, bool earned) {
    return [tier, earned](nxui::Renderer& ren, const nxui::Rect& area, float opacity) {
        drawMedal(ren, area.center(), std::min(area.height * 0.5f, area.width * 0.43f), tier, opacity, earned);
    };
}

} // namespace switchu::medals
