#pragma once
#include <nxui/widgets/Widget.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Silhouette.hpp>
#include <functional>


class SelectionCursor : public nxui::Widget {
public:
    SelectionCursor();

    void moveTo(const nxui::Rect& target, float duration = 0.2f);
    void moveTo(const nxui::Rect& target, float cornerRadius, float duration);
    nxui::Rect currentRect() const;
    void setColor(const nxui::Color& c) { m_color = c; }
    void setCornerRadius(float r)  { m_cornerRadius.setImmediate(r); }
    void setBorderWidth(float w)   { m_borderWidth = w; }
    // How what it frames is turned (nxui::Tilt), asked as it is drawn.
    void setAngles(std::function<nxui::Vec2()> angles) { m_angles = std::move(angles); }
    // The contour of what it frames, at that size, if it is not a rounded rect.
    using ShapeOf = std::function<nxui::Silhouette(const nxui::Rect&, float radius)>;
    void setShape(ShapeOf shape) { m_shape = std::move(shape); }
    // What it frames shows by itself that it is chosen: nothing is drawn.
    void setHidden(std::function<bool()> hidden) { m_hidden = std::move(hidden); }
    void setMotionPaused(bool paused);
    bool motionPaused() const { return m_motionPaused; }
    void setInstantMotion(bool instant);
    bool instantMotion() const { return m_instantMotion; }

protected:
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& ren) override;

private:
    float computeAdaptiveDuration(const nxui::Rect& target, float targetCornerRadius, float baseDuration) const;

    std::function<nxui::Vec2()> m_angles;
    ShapeOf m_shape;
    std::function<bool()> m_hidden;
    nxui::AnimatedFloat m_x, m_y, m_w, m_h;
    nxui::AnimatedFloat m_cornerRadius;
    nxui::Color m_color {0.f, 0.75f, 1.f, 1.f};
    float m_borderWidth  = 3.f;
    float m_time = 0.f;
    float m_waveSpeed = 3.5f;
    bool  m_initialized = false;
    bool  m_motionPaused = false;
    bool  m_instantMotion = false;
    float m_teleportPulse = 0.f;
};
