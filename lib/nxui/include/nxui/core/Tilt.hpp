#pragma once
#include <nxui/core/Types.hpp>
#include <cmath>

namespace nxui {

// How far from the screen the eye stands, in canvas pixels. One value for all:
// a tile and the ring around it must turn alike.
constexpr float kTiltEye = 1200.f;

// A flat drawing turned in space around its pivot. x turns it to look right,
// y to look up (radians); depth z is toward the eye.
class Tilt {
public:
    Tilt() = default;
    Tilt(const Vec2& pivot, const Vec2& angles)
        : m_pivot(pivot), m_cx(std::cos(angles.x)), m_sx(std::sin(angles.x)),
          m_cy(std::cos(angles.y)), m_sy(std::sin(angles.y)) {}

    // From here on it also folds, before it turns: around the level line at y,
    // what is under the line toward the eye. An angle of 0 unfolds it.
    void fold(float y, float angle) { m_foldY = y; m_cf = std::cos(angle); m_sf = std::sin(angle); }

    struct Point { float x, y, w; }; // on the screen; w is its distance (1 = the screen)

    Point project(float x, float y, float z) const {
        const float under = y - m_foldY;
        y = m_foldY + under * m_cf - z * m_sf;
        z = under * m_sf + z * m_cf;
        const float dx = x - m_pivot.x, dy = y - m_pivot.y;
        const float turned = z * m_cx - dx * m_sx;
        const float w = 1.f - (dy * m_sy + turned * m_cy) / kTiltEye;
        return {m_pivot.x + (dx * m_cx + z * m_sx) / w,
                m_pivot.y + (dy * m_cy - turned * m_sy) / w, w};
    }

private:
    Vec2 m_pivot{};
    float m_foldY = 0.f, m_cf = 1.f, m_sf = 0.f;
    float m_cx = 1.f, m_sx = 0.f, m_cy = 1.f, m_sy = 0.f;
};

} // namespace nxui
