#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <array>

namespace nxui {

// The faces of the edge that look at the eye, each with the light of its side.
void Renderer::drawTiltSides(const Rect& r, float radius, float depth, const Color& color) {
    if (!m_tilted || depth <= 0.f) return;
    constexpr int kSteps = 6; // per corner
    struct Edge { Vec2 at, out; };
    std::array<Edge, 4 * (kSteps + 1)> edge;
    const float rad = std::clamp(radius, 0.f, std::min(r.width, r.height) * 0.5f);
    std::size_t n = 0;
    for (int corner = 0; corner < 4; ++corner) { // from the top left one, clockwise
        const bool right = corner == 1 || corner == 2, bottom = corner >= 2;
        const Vec2 centre{right ? r.right() - rad : r.x + rad, bottom ? r.bottom() - rad : r.y + rad};
        for (int i = 0; i <= kSteps; ++i) {
            const float angle = 1.5707963f * (corner + 2.f + static_cast<float>(i) / kSteps);
            const Vec2 out{std::cos(angle), std::sin(angle)};
            edge[n++] = {centre + out * rad, out};
        }
    }

    bindTexture(-1);
    const auto put = [&](const Edge& e, float outward, float z, const Color& c) {
        m_tiltZ = z;
        addVertex(e.at.x + e.out.x * outward, e.at.y + e.out.y * outward, 0.f, 0.f, c);
    };
    for (std::size_t i = 0; i < n; ++i) {
        const Edge &a = edge[i], &b = edge[(i + 1) % n];
        const auto pa = m_tilt.project(a.at.x, a.at.y, 0.f), pb = m_tilt.project(b.at.x, b.at.y, 0.f),
                   back = m_tilt.project(a.at.x, a.at.y, -depth);
        if ((pb.x - pa.x) * (back.y - pa.y) - (pb.y - pa.y) * (back.x - pa.x) >= 0.f)
            continue; // it looks away
        const float light = 0.78f - 0.28f * (a.out.y + b.out.y) * 0.5f;
        const Color solid{color.r * light, color.g * light, color.b * light, color.a};
        const Color clear = solid.withAlpha(0.f);
        // From just under the front's own soft edge to the back, and one pixel
        // that fades out: these faces have no other smoothing.
        put(a, -1.f, 0.f, solid); put(b, -1.f, 0.f, solid); put(b, 0.f, -depth, solid);
        put(a, -1.f, 0.f, solid); put(b, 0.f, -depth, solid); put(a, 0.f, -depth, solid);
        put(a, 0.f, -depth, solid); put(b, 0.f, -depth, solid); put(b, 1.2f, -depth, clear);
        put(a, 0.f, -depth, solid); put(b, 1.2f, -depth, clear); put(a, 1.2f, -depth, clear);
    }
    m_tiltZ = 0.f;
}

} // namespace nxui
