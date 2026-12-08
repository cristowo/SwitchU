#pragma once

#include <nxui/core/Animation.hpp>
#include <nxui/widgets/Widget.hpp>

class FolderBackdrop final : public nxui::Widget {
public:
    void show(bool instant = false, const nxui::Rect& anchor = {}, float dur = 0.28f);
    void hide(float dur = 0.24f);
    // Fade out drawn above the live HOME (renderOnTop) so icons and wallpaper
    // sharpen together instead of the icons popping in crisp first.
    void hideOnTop(float dur) { m_onTop = true; hide(dur); }
    void renderOnTop(nxui::Renderer& renderer) { if (m_onTop && isVisible()) draw(renderer); }
    bool active() const { return isVisible() || m_opacity.value() > 0.01f; }
    void setCanvasSize(float width, float height) {
        m_canvasW = width > 1.f ? width : 1280.f;
        m_canvasH = height > 1.f ? height : 720.f;
    }

protected:
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& renderer) override { if (!m_onTop) draw(renderer); }

private:
    void draw(nxui::Renderer& renderer);
    bool                m_onTop = false;
    nxui::AnimatedFloat m_opacity;
    nxui::Vec2          m_anchor{640.f, 360.f};
    float               m_canvasW = 1280.f;
    float               m_canvasH = 720.f;
};
