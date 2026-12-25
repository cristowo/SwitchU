#pragma once
#include <nxui/core/Silhouette.hpp>
#include <nxui/core/Tilt.hpp>
#include <utility>
#include <vector>

namespace nxui {

// A flat shape with a thickness, its front at that height over the table.
struct Plate {
    Silhouette shape;
    float top = 0.f, depth = 0.f;
    float foldY = 0.f, fold = 0.f; // Tilt::fold
};

// What some plates that touch cover on the screen once turned: around their
// fronts, their backs and the edges between them. Followed from the top down at
// both sides, so that the steps of a shape (a tab, a foot) stay in it.
inline Silhouette solidContour(const Tilt& tilt, const Plate* plates, std::size_t plateCount) {
    std::vector<std::pair<Vec2, Vec2>> sides;
    std::vector<float> levels;
    for (const Plate* plate = plates; plate != plates + plateCount; ++plate) {
        Tilt folded = tilt;
        folded.fold(plate->foldY, plate->fold);
        const auto at = [&](std::size_t i, float z) {
            const auto p = folded.project(plate->shape[i].at.x, plate->shape[i].at.y, z);
            return Vec2{p.x, p.y};
        };
        const std::size_t count = plate->shape.size();
        sides.reserve(sides.size() + count * 3);
        levels.reserve(levels.size() + count * 2);
        for (std::size_t i = 0; i < count; ++i) {
            const Vec2 front = at(i, plate->top), back = at(i, plate->top - plate->depth);
            sides.push_back({front, at(i + 1, plate->top)});
            sides.push_back({back, at(i + 1, plate->top - plate->depth)});
            sides.push_back({front, back});
            levels.push_back(front.y);
            levels.push_back(back.y);
        }
    }
    if (levels.empty()) return {};
    std::sort(levels.begin(), levels.end());
    std::vector<Vec2> left, right;
    const auto cut = [&](float y) { // how far it goes to both sides there
        float low = 1e9f, high = -1e9f;
        for (const auto& [a, b] : sides) {
            if (y < std::min(a.y, b.y) || y > std::max(a.y, b.y)) continue;
            const float t = std::fabs(b.y - a.y) < 1e-4f ? 0.f : (y - a.y) / (b.y - a.y);
            const float x = a.x + (b.x - a.x) * t;
            low = std::min(low, x);
            high = std::max(high, x);
        }
        if (low > high) return;
        left.push_back({low, y});
        right.push_back({high, y});
    };
    // Just over and just under each corner: a level edge is a jump.
    constexpr float kNear = 0.05f;
    float last = -1e9f;
    for (const float y : levels) {
        if (y - last < 0.2f) continue;
        last = y;
        if (y > levels.front() + kNear) cut(y - kNear);
        if (y < levels.back() - kNear) cut(y + kNear);
    }
    if (left.empty()) return {};
    std::vector<Vec2> around(right);
    around.insert(around.end(), left.rbegin(), left.rend());
    // As few points as tell the same, and no more than a Silhouette takes.
    std::vector<Silhouette::Corner> corners;
    for (float loose = 0.10f;; loose *= 1.6f) {
        corners.clear();
        for (std::size_t i = 0; i < around.size(); ++i) {
            const Vec2 p = around[i], from = corners.empty() ? around.back() : corners.back().at;
            const Vec2 next = around[(i + 1) % around.size()] - from, here = p - from;
            const float length = std::hypot(next.x, next.y);
            if (std::hypot(here.x, here.y) < 0.4f) continue;
            const float along = (here.x * next.x + here.y * next.y) / std::max(0.001f, length);
            if (length > 0.4f && along > 0.f && along < length
                && std::fabs(here.x * next.y - here.y * next.x) < loose * length) continue;
            corners.push_back({p});
        }
        if (corners.size() <= Silhouette::kMost) break;
    }
    return {corners.data(), corners.size()};
}

inline Silhouette solidContour(const Tilt& tilt, const Silhouette& shape, float depth) {
    const Plate plate{shape, 0.f, depth};
    return solidContour(tilt, &plate, 1);
}

} // namespace nxui
