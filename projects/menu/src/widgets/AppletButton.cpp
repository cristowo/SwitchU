#include "AppletButton.hpp"
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>


AppletButton::AppletButton() {
    setCornerRadius(16.f);
    setPadding(6.f);
    setLiquidGlassEnabled(true);
    setForceLiquidGlass(true);
    setBlurEnabled(false);
    setBorderWidth(2.2f);
    m_i18nListenerId = nxui::I18n::instance().addLanguageChangedListener([this]() {
        refreshLocalizedLabel();
    });
}

AppletButton::~AppletButton() {
    nxui::I18n::instance().removeLanguageChangedListener(m_i18nListenerId);
}

void AppletButton::setLabel(const std::string& l) {
    m_useLabelKey = false;
    m_labelSource = l;
    refreshLocalizedLabel();
}

void AppletButton::setLabelKey(const std::string& key, const std::string& fallback) {
    m_useLabelKey = true;
    m_labelKey = key;
    m_labelFallback = fallback.empty() ? key : fallback;
    refreshLocalizedLabel();
}

void AppletButton::refreshLocalizedLabel() {
    if (m_useLabelKey)
        m_label = nxui::I18n::instance().tr(m_labelKey, m_labelFallback);
    else
        m_label = nxui::I18n::instance().tr(m_labelSource, m_labelSource);
    setAccessibilityLabel(m_label);
}

void AppletButton::syncIconTint() {
    m_drawContrastMask = false;
    if (m_iconAdaptive && !m_iconUsesColorArtwork) {
        m_iconTint = m_iconChromeTint;
        return;
    }

    // Animated WebP frames keep authored colour.
    if (m_iconUsesColorArtwork) {
        m_iconTint = nxui::Color::white();
        return;
    }

    // Theme > Options > Adaptive icon contrast: when armed (single-row + hero),
    // colour packs follow HOME chrome textPrimary — same light/dark flip as
    // mono glyphs. Off / no hero keeps authored (or custom-tint) pixels.
    if (m_colourContrastAdapt && m_iconContrastMask && m_iconContrastMask->valid()
        && !m_iconAdaptive) {
        m_drawContrastMask = true;
        m_iconTint = m_iconChromeTint;
        return;
    }

    // Custom tint is baked into the colour texture via HSL adjust on load —
    // draw authored (shifted) pixels with identity multiply.
    m_iconTint = nxui::Color::white();
}

void AppletButton::onContentUpdate(float dt) {
    if (m_jiggle) m_jigglePhase += dt;
    if (m_suspended) m_pulse += dt * 3.f;
}

void AppletButton::render(nxui::Renderer& ren) {
    if (!m_jiggle) {
        nxui::GlassWidget::render(ren);
        return;
    }
    // GlossyIcon's carried-tile wobble, drawn by shifting the rect for this
    // frame only (layout, focus ring and hit tests keep the real one).
    const nxui::Rect real = m_rect;
    const float p = m_jigglePhase;
    const float sq = std::sin(p * 10.2f);
    const float w = real.width * (1.f + 0.012f * sq);
    const float h = real.height * (1.f - 0.012f * sq);
    m_rect = {real.x + (real.width - w) * 0.5f + 2.2f * std::sin(p * 9.0f),
              real.y + (real.height - h) * 0.5f + 1.8f * std::sin(p * 11.3f), w, h};
    nxui::GlassWidget::render(ren);
    m_rect = real;
}

void AppletButton::onContentRender(nxui::Renderer& ren) {
    nxui::Texture* tex = m_icon;
    if (m_drawContrastMask && m_iconContrastMask && m_iconContrastMask->valid())
        tex = m_iconContrastMask;
    if (!tex || !tex->valid()) return;

    nxui::Rect cr = contentRect();

    float iconSz = std::min(cr.width, cr.height);
    float ix = cr.x + (cr.width  - iconSz) * 0.5f;
    float iy = cr.y + (cr.height - iconSz) * 0.5f;

    float iconCorner = m_iconCircular ? (iconSz * 0.5f) : (cornerRadius() - 4.f);
    ren.drawTextureRounded(tex, {ix, iy, iconSz, iconSz},
                           iconCorner,
                           m_iconTint.withAlpha(m_iconTint.a * m_opacity));

    if (m_suspended) {
        // Same mark as a suspended HOME tile: breathing green ring + play badge.
        const float a = m_opacity;
        const float pulse = 0.5f + 0.5f * std::sin(m_pulse);
        const nxui::Color glow(0.20f, 0.92f, 0.50f, 1.f);
        const nxui::Rect r = m_rect;
        const float rad = cornerRadius();
        ren.drawRoundedRectOutline(r.expanded(2.f), glow.withAlpha((0.55f + 0.35f * pulse) * a),
                                   rad + 2.f, 3.f);
        const float badge = std::max(14.f, r.width * 0.26f);
        const nxui::Vec2 c{r.x + r.width - badge * 0.5f - 2.f, r.y + r.height - badge * 0.5f - 2.f};
        ren.drawCircle(c, badge * 0.5f, nxui::Color(0.06f, 0.10f, 0.08f, 0.90f * a), 16);
        const float th = badge * 0.45f, tw = th * 0.85f;
        ren.drawTriangle({c.x - tw * 0.35f, c.y - th * 0.5f}, {c.x - tw * 0.35f, c.y + th * 0.5f},
                         {c.x + tw * 0.65f, c.y}, glow.withAlpha(0.98f * a));
    }
}
