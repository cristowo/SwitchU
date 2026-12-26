#include "LayoutFlipButton.hpp"
#include "DateTimeWidget.hpp"
#include "MaterialIcon.hpp"
#include "icons/PackGlyphs.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <cmath>

LayoutFlipButton::LayoutFlipButton() {
    setTag("layoutFlip");
    setFocusable(true);
    setActivateOnFirstTouch(true);
    refreshAccessibility();
}

void LayoutFlipButton::setView(HomeView view, HomeView next) {
    const bool flipped = m_view != view;
    m_view = view;
    m_next = next;
    if (!flipped) {
        refreshAccessibility();
        return;
    }
    // Boot/first build sets the initial state; only real flips pulse.
    if (m_pulseArmed)
        m_pulseT = 0.f;
    m_pulseArmed = true;
    refreshAccessibility();
}

void LayoutFlipButton::onUpdate(float dt) {
    if (m_pulseT < kPulseDuration)
        m_pulseT = std::min(kPulseDuration, m_pulseT + dt);
}

void LayoutFlipButton::ensureIcon(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                                  const std::string& path) {
    if (m_iconLoadAttempted && m_iconPath == path)
        return;
    m_iconLoadAttempted = true;
    m_iconPath = path;
    m_icon = nxui::Texture();
    m_iconContrastMask = nxui::Texture();
    m_iconAdaptive = false;
    if (path.empty())
        return;
    float meanLuma = 0.5f;
    if (!switchu::icons::loadMaybeAdaptiveIcon(m_icon, gpu, ren, path,
                                               &m_iconAdaptive, 128,
                                               &meanLuma, &m_iconContrastMask,
                                               m_hslAdjust.enabled ? &m_hslAdjust : nullptr)) {
        m_iconAdaptive = false;
        return;
    }
    m_iconMeanLuma = meanLuma;
}

void LayoutFlipButton::reloadIcon(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                                  const std::string& path) {
    m_iconLoadAttempted = false;
    m_iconAdaptive = false;
    ensureIcon(gpu, ren, path);
}

void LayoutFlipButton::setColourIconContrast(bool enabled) {
    m_colourContrastAdapt = enabled;
}

void LayoutFlipButton::setIconHslAdjust(const switchu::icons::HslAdjust& adj) {
    m_hslAdjust = adj;
}

void LayoutFlipButton::refreshAccessibility() {
    auto& i18n = nxui::I18n::instance();
    setAccessibilityLabel(i18n.tr("hint.switch_layout", "Switch view"));
    setAccessibilityRole(i18n.tr("accessibility.roles.button", "button"));
    setAccessibilityHint(m_next == HomeView::Row ? i18n.tr("layout.flip_to_line", "Switch to cover view.")
        : m_next == HomeView::Cartridges
            ? i18n.tr("page_tools.view", "View") + ": " + i18n.tr("game.view_cartridges", "Shelf")
            : i18n.tr("layout.flip_to_grid", "Switch to grid view."));
}

void LayoutFlipButton::drawFallbackIcon(nxui::Renderer& ren, const nxui::Color& ink,
                                        float scale) {
    const nxui::Rect c = m_clock->iconRect();
    const float side = c.height;
    const float cx = c.x + c.width * 0.5f;
    const float cy = c.y + c.height * 0.5f;
    const float r = side * 0.34f * scale;
    // Two opposing arcs with chevron heads (camera flip).
    constexpr int kSegs = 14;
    for (int pass = 0; pass < 2; ++pass) {
        const float a0 = pass == 0 ? (-40.f * 3.14159265f / 180.f)
                                   : (140.f * 3.14159265f / 180.f);
        const float a1 = pass == 0 ? (140.f * 3.14159265f / 180.f)
                                   : (320.f * 3.14159265f / 180.f);
        nxui::Vec2 prev{cx + std::cos(a0) * r, cy + std::sin(a0) * r};
        for (int i = 1; i <= kSegs; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kSegs);
            const float a = a0 + (a1 - a0) * t;
            nxui::Vec2 p{cx + std::cos(a) * r, cy + std::sin(a) * r};
            ren.drawLine(prev, p, ink, 2.4f);
            prev = p;
        }
        const float tip = side * 0.14f * scale;
        const float ang = a1;
        const float tx = cx + std::cos(ang) * r;
        const float ty = cy + std::sin(ang) * r;
        const float ox = -std::sin(ang);
        const float oy = std::cos(ang);
        const float bx = std::cos(ang);
        const float by = std::sin(ang);
        ren.drawLine({tx, ty},
                     {tx - bx * tip + ox * tip * 0.55f, ty - by * tip + oy * tip * 0.55f},
                     ink, 2.4f);
        ren.drawLine({tx, ty},
                     {tx - bx * tip - ox * tip * 0.55f, ty - by * tip - oy * tip * 0.55f},
                     ink, 2.4f);
    }
}

void LayoutFlipButton::resolveDrawStyle(nxui::Color& ink,
                                        const nxui::Texture*& tex) const {
    const float a = opacity();
    tex = m_icon.valid() ? &m_icon : nullptr;

    if (m_iconAdaptive && m_theme) {
        ink = m_theme->textPrimary.withAlpha(0.92f * a);
        return;
    }

    // Single-row + hero: follow HOME chrome like mono glyphs.
    if (m_colourContrastAdapt && !m_iconAdaptive && m_iconContrastMask.valid() && m_theme) {
        tex = &m_iconContrastMask;
        ink = m_theme->textPrimary.withAlpha(0.92f * a);
        return;
    }

    // Custom tint is baked into m_icon via HSL adjust on load.
    ink = nxui::Color::white().withAlpha(0.92f * a);
}

void LayoutFlipButton::onRender(nxui::Renderer& ren) {
    if (!m_clock)
        return;
    nxui::Color ink = nxui::Color::white();
    const nxui::Texture* tex = nullptr;
    resolveDrawStyle(ink, tex);

    // Brief swell on the switch frame — enough feedback to read as a toggle
    // without competing with the tiles morphing underneath.
    float scale = 1.f;
    if (m_pulseT < kPulseDuration) {
        const float t = std::clamp(m_pulseT / kPulseDuration, 0.f, 1.f);
        scale = 1.f + 0.16f * std::sin(t * 3.14159265f) * (1.f - t * 0.5f);
    }

    const nxui::Rect c = m_clock->iconRect();
    const float edge = c.height * scale;
    const float cx = c.x + c.width * 0.5f;
    const float cy = c.y + c.height * 0.5f;
    // Target mode: cover art when in grid (switch to cover), then the cartridge, then the grid.
    // A pack's own pair wins over the Material glyphs.
    using switchu::icons::PackSlot;
    if (const auto* g = switchu::icons::packGlyph(
            m_next == HomeView::Grid ? PackSlot::ViewGrid
            : m_next == HomeView::Row ? PackSlot::ViewCover : PackSlot::ViewCartridges)) {
        switchu::icons::drawPackGlyph(ren, *g, {cx - edge * 0.5f, cy - edge * 0.5f, edge, edge},
                                      ink, true);
        return;
    }
    const std::uint32_t cp = m_next == HomeView::Grid ? 0xE8F0  // view_module
        : m_next == HomeView::Row ? 0xE3F4                       // image: cover / single-row
        : 0xE623;                                            // sd_card, as the cartridges' tabs
    if (switchu::material::drawCentered(ren, m_iconFont, cp,
                                        {cx, cy}, ink, edge))
        return;
    if (tex && tex->valid()) {
        ren.drawTexture(tex,
                        {cx - edge * 0.5f, cy - edge * 0.5f, edge, edge},
                        ink);
        return;
    }
    drawFallbackIcon(ren, ink, scale);
}
