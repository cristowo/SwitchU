#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>

namespace nxui {

// The faces of the edge that look at the eye, each with the light of its side.
void Renderer::drawTiltSides(const Silhouette& shape, float depth, const Color& color) {
    if (!m_tilted || depth <= 0.f) return;
    bindTexture(-1);
    const float front = m_tiltZ;
    const auto put = [&](const Silhouette::Point& e, float outward, float z, const Color& c) {
        m_tiltZ = front + z;
        addVertex(e.at.x + e.out.x * outward, e.at.y + e.out.y * outward, 0.f, 0.f, c);
    };
    // Where the shape turns in, one face can hide part of another: the far ones
    // go first.
    std::array<std::pair<float, std::uint8_t>, 72> order;
    const std::size_t count = std::min(shape.size(), order.size());
    for (std::size_t i = 0; i < count; ++i) {
        const Vec2 mid = (shape[i].at + shape[i + 1].at) * 0.5f;
        order[i] = {shape.plain() ? 0.f : -m_tilt.project(mid.x, mid.y, front).w, static_cast<std::uint8_t>(i)};
    }
    if (!shape.plain()) std::sort(order.begin(), order.begin() + count);
    for (std::size_t n = 0; n < count; ++n) {
        const std::size_t i = order[n].second;
        const auto &a = shape[i], &b = shape[i + 1];
        const auto pa = m_tilt.project(a.at.x, a.at.y, front), pb = m_tilt.project(b.at.x, b.at.y, front),
                   back = m_tilt.project(a.at.x, a.at.y, front - depth);
        if ((pb.x - pa.x) * (back.y - pa.y) - (pb.y - pa.y) * (back.x - pa.x) >= 0.f)
            continue; // it looks away
        const float dx = b.at.x - a.at.x, dy = b.at.y - a.at.y;
        const float light = 0.78f + 0.28f * dx / std::max(0.001f, std::hypot(dx, dy)); // more from above
        const Color solid{color.r * light, color.g * light, color.b * light, color.a};
        const Color clear = solid.withAlpha(0.f);
        // From just under the front's own soft edge to the back, and one pixel
        // that fades out: these faces have no other smoothing.
        put(a, -1.f, 0.f, solid); put(b, -1.f, 0.f, solid); put(b, 0.f, -depth, solid);
        put(a, -1.f, 0.f, solid); put(b, 0.f, -depth, solid); put(a, 0.f, -depth, solid);
        put(a, 0.f, -depth, solid); put(b, 0.f, -depth, solid); put(b, 1.2f, -depth, clear);
        put(a, 0.f, -depth, solid); put(b, 1.2f, -depth, clear); put(a, 1.2f, -depth, clear);
    }
    m_tiltZ = front;
}

void Renderer::drawSilhouette(const Silhouette& shape, const Color& top, const Color& bottom) {
    if (shape.size() < 3) return;
    Vec2 low = shape[0].at, high = low;
    for (std::size_t i = 1; i < shape.size(); ++i) {
        const Vec2& p = shape[i].at;
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    bindTexture(-1);
    // Filled from a point that sees all of the contour: the middle or, when
    // something juts out near the top (a tab, a wider lip), one up there.
    Vec2 mid = (low + high) * 0.5f;
    const auto seesAll = [&](const Vec2& from) {
        for (std::size_t i = 0; i < shape.size(); ++i) {
            const Vec2 a = shape[i].at - from, b = shape[i + 1].at - from;
            if (a.x * b.y - b.x * a.y < -0.01f) return false;
        }
        return true;
    };
    if (const Vec2 above{mid.x, low.y + (high.y - low.y) * 0.15f}; !seesAll(mid) && seesAll(above))
        mid = above;
    const auto put = [&](const Vec2& p, float alpha) {
        const Color c = Color::lerp(top, bottom, std::clamp((p.y - low.y) / std::max(1.f, high.y - low.y), 0.f, 1.f));
        addVertex(p.x, p.y, 0.f, 0.f, c.withAlpha(c.a * alpha));
    };
    for (std::size_t i = 0; i < shape.size(); ++i) {
        const auto &a = shape[i], &b = shape[i + 1];
        const Vec2 a0 = a.at - a.out * 0.5f, b0 = b.at - b.out * 0.5f; // soft for a pixel
        const Vec2 a1 = a.at + a.out * 0.5f, b1 = b.at + b.out * 0.5f;
        put(mid, 1.f); put(a0, 1.f); put(b0, 1.f);
        put(a0, 1.f); put(a1, 0.f); put(b1, 0.f);
        put(a0, 1.f); put(b1, 0.f); put(b0, 1.f);
    }
}

void Renderer::drawRing(const Rect& r, float radius, const Silhouette& shape, float outward, float width,
                        const Color& color) {
    if (shape.plain() || shape.size() == 0) {
        drawRoundedRectOutline(r.expanded(outward), color, radius + outward, width);
        return;
    }
    bindTexture(-1);
    const Color clear = color.withAlpha(0.f);
    struct Line { float at; const Color& color; }; // soft for a pixel on both sides
    const Line lines[] = {{outward + 0.5f, clear}, {outward - 0.5f, color},
                          {outward - width + 0.5f, color}, {outward - width - 0.5f, clear}};
    const auto put = [&](const Silhouette::Point& e, const Line& line) {
        addVertex(e.at.x + e.out.x * line.at, e.at.y + e.out.y * line.at, 0.f, 0.f, line.color);
    };
    for (std::size_t i = 0; i < shape.size(); ++i) {
        const auto &a = shape[i], &b = shape[i + 1];
        for (int k = 0; k < 3; ++k) {
            put(a, lines[k]); put(b, lines[k]); put(b, lines[k + 1]);
            put(a, lines[k]); put(b, lines[k + 1]); put(a, lines[k + 1]);
        }
    }
}

} // namespace nxui
