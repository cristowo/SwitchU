#include "PageIndicator.hpp"
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>

PageIndicator::PageIndicator() {
    setPadding(10.f, 18.f, 10.f, 18.f);
}

void PageIndicator::setPageCount(int total) {
    int clampedTotal = std::max(1, total);
    if (clampedTotal == m_total && m_geometryReady) return;

    m_total = clampedTotal;
    m_current = std::clamp(m_current, 0, m_total - 1);
    updateGeometryFromContent();
}

void PageIndicator::setCurrentPage(int page) {
    int clamped = std::clamp(page, 0, std::max(0, m_total - 1));
    if (clamped == m_current) return;
    m_previous = m_current;
    m_current = clamped;
    m_popT = 0.f;
}

void PageIndicator::placeOnCanvas(float canvasWidth, float y) {
    m_layoutWidth = std::max(1.f, canvasWidth);
    m_rect.y = y;
    // Width/height come from sizeToFit; force a re-fit even when page count
    // is unchanged (orientation cycling used to leave a full-strip pill).
    m_geometryReady = false;
    updateGeometryFromContent();
}

void PageIndicator::onUpdate(float dt) {
    m_editT = m_editing ? m_editT + dt : 0.f;
    if (m_popT < kDotPopDuration)
        m_popT = std::min(kDotPopDuration, m_popT + dt);
}

void PageIndicator::updateGeometryFromContent() {
    if (m_rect.width > 0.f)
        m_layoutWidth = std::max(m_layoutWidth, m_rect.width);

    float topY = m_rect.y;
    sizeToFit();
    setCornerRadius(m_rect.height * 0.5f);
    m_rect.x = (m_layoutWidth - m_rect.width) * 0.5f;
    m_rect.y = topY;
    m_geometryReady = true;
}

void PageIndicator::onContentRender(nxui::Renderer& ren) {
    nxui::Rect cr = contentRect();
    if (m_total <= 1) return;

    constexpr float dotR = 4.f;
    constexpr float gap  = 14.f;

    float dotsW = m_total * dotR * 2.f + (m_total - 1) * gap;
    float startX = cr.x + (cr.width - dotsW) * 0.5f;
    float cy = cr.y + cr.height * 0.5f;
    float op = m_opacity;

    nxui::Color inactive = m_theme ? m_theme->pageIndicator : nxui::Color(1.f, 1.f, 1.f, 0.35f);
    nxui::Color active   = m_hasActiveColor
        ? m_activeColor
        : (m_theme ? m_theme->pageIndicatorActive : nxui::Color(1.f, 1.f, 1.f, 0.95f));

    // Pop: the fresh dot swells then settles while a ripple fades outwards,
    // echoing the page slide without moving the pill's layout.
    const bool popping = m_popT < kDotPopDuration;
    const float popP = popping
        ? std::clamp(m_popT / kDotPopDuration, 0.f, 1.f) : 1.f;
    float activeR = dotR * (1.f + 0.34f * std::sin(popP * 3.14159265f));
    // Moving a page: every dot breathes a little, the page's own one more,
    // with a halo and an arrow either side.
    const float breath = m_editing ? 0.5f + 0.5f * std::sin(m_editT * 6.28318f * 1.4f) : 0.f;
    if (m_editing)
        activeR = dotR * (1.45f + 0.35f * breath);
    const float hold = std::clamp(m_hold, 0.f, 1.f);
    const float holdScale = 1.f + 0.55f * hold;
    // The active dot travels from the page it left (eased like the pop).
    const float travel = 1.f - (1.f - popP) * (1.f - popP) * (1.f - popP);

    const float step = dotR * 2.f + gap;
    for (int i = 0; i < m_total; ++i) {
        float cx = startX + i * step + dotR;
        if (i == m_current && popping)
            cx = startX + (m_previous + (m_current - m_previous) * travel) * step + dotR;
        nxui::Color c = (i == m_current) ? active : inactive;
        if (hold > 0.f && !m_editing) {
            ren.drawCircle({cx, cy}, dotR * holdScale + 2.f + 6.f * hold,
                           active.withAlpha(active.a * 0.22f * hold * op), 20);
        }
        if (m_editing && i == m_current) {
            ren.drawCircle({cx, cy}, activeR + 5.f + 3.f * breath,
                           active.withAlpha(active.a * (0.18f + 0.16f * breath) * op), 24);
            for (const float side : {-1.f, 1.f}) {
                const float ax = cx + side * (activeR + 9.f + 2.f * breath);
                ren.drawTriangle({ax + side * 4.f, cy}, {ax - side * 1.f, cy - 4.f},
                                 {ax - side * 1.f, cy + 4.f}, active.withAlpha(active.a * op));
            }
        } else if (m_editing) {
            c = c.withAlpha(c.a * (0.75f + 0.25f * breath));
        }
        if (i == m_current && popping) {
            const float ringR = dotR + 11.f * popP;
            ren.drawCircle({cx, cy}, ringR,
                           active.withAlpha(active.a * 0.30f * (1.f - popP) * op), 20);
        }
        const float r = ((i == m_current) ? activeR : dotR) * (m_editing ? 1.f : holdScale);
        ren.drawCircle({cx, cy}, r, c.withAlpha(c.a * op), 16);
    }

}

nxui::Vec2 PageIndicator::computeContentSize() const {
    if (m_total <= 1) return {0.f, 0.f};

    constexpr float dotR = 4.f;
    constexpr float gap  = 14.f;

    float dotsW = m_total * dotR * 2.f + (m_total - 1) * gap;
    float dotsH = dotR * 2.f;
    return {dotsW, dotsH};
}
