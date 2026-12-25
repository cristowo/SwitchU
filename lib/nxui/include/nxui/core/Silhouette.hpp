#pragma once
#include <nxui/core/Types.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>

namespace nxui {

// The contour of a shape as points that go clockwise. `out` is the way out of
// it there: moved along it, the points make the same contour, larger.
class Silhouette {
public:
    static constexpr std::size_t kMost = 72;
    struct Point { Vec2 at, out; };
    // Where two sides meet, before it is rounded. (Those that turn into the
    // shape stay sharp.)
    struct Corner { Vec2 at; float radius = 0.f; };

    Silhouette() = default;
    Silhouette(const Rect& r, float radius)
        : Silhouette({{{r.right(), r.bottom()}, radius}, {{r.x, r.bottom()}, radius},
                      {{r.x, r.y}, radius}, {{r.right(), r.y}, radius}}) {
        m_plain = true;
    }
    Silhouette(std::initializer_list<Corner> corners) : Silhouette(corners.begin(), corners.size()) {}
    Silhouette(const Corner* corners, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i)
            round(corners[(i + count - 1) % count].at, corners[i], corners[(i + 1) % count].at);
    }

    static Silhouette circle(const Vec2& centre, float radius, bool plain = true) {
        constexpr int kPoints = 64;
        Silhouette s;
        for (int i = 0; i < kPoints; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / kPoints;
            const Vec2 out{std::cos(a), std::sin(a)};
            s.add(centre + out * radius, out);
        }
        s.m_plain = plain;
        return s;
    }

    // Just a rounded rect: the renderer has a smoother one of its own.
    bool plain() const { return m_plain; }
    std::size_t size() const { return m_size; }
    const Point& operator[](std::size_t i) const { return m_points[i % m_size]; }

private:
    // For a quarter of a turn: as few as stay within a sixth of a pixel.
    static int quarterSteps(float radius) {
        return std::clamp(static_cast<int>(std::ceil(1.36f * std::sqrt(radius))), 1, 6);
    }

    void add(const Vec2& at, const Vec2& out) {
        if (m_size < m_points.size()) m_points[m_size++] = {at, out};
    }

    void round(const Vec2& before, const Corner& corner, const Vec2& after) {
        const Vec2 in = corner.at - before, away = after - corner.at;
        const float inLength = std::hypot(in.x, in.y), awayLength = std::hypot(away.x, away.y);
        if (inLength < 0.001f || awayLength < 0.001f) return;
        const Vec2 n1{in.y / inLength, -in.x / inLength}, n2{away.y / awayLength, -away.x / awayLength};
        const float dot = n1.x * n2.x + n1.y * n2.y, turn = n1.x * n2.y - n1.y * n2.x;
        const Vec2 miter = (n1 + n2) * (1.f / std::max(0.1f, 1.f + dot));
        const float angle = std::atan2(turn, dot), tangent = std::tan(angle * 0.5f);
        const float radius = tangent > 0.001f
            ? std::min(corner.radius, std::min(inLength, awayLength) * 0.5f / tangent) : 0.f;
        if (radius <= 0.f) {
            add(corner.at, miter);
            return;
        }
        const Vec2 centre = corner.at - miter * radius;
        const float from = std::atan2(n1.y, n1.x);
        const int steps = std::max(1, static_cast<int>(std::lround(quarterSteps(radius) * angle / 1.5707963f)));
        for (int i = 0; i <= steps; ++i) {
            const float a = from + angle * static_cast<float>(i) / static_cast<float>(steps);
            const Vec2 out{std::cos(a), std::sin(a)};
            add(centre + out * radius, out);
        }
    }

    std::array<Point, kMost> m_points;
    std::size_t m_size = 0;
    bool m_plain = false;
};

} // namespace nxui
