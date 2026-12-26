#include "PageIndicator.hpp"
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>

PageIndicator::PageIndicator() {
    setPadding(10.f, 18.f, 10.f, 18.f);
}

void PageIndicator::setLabel(const std::string& label) {
    if (label == m_label) return;
    m_label = label;
    m_geometryReady = false;
    updateGeometryFromContent();
}

float PageIndicator::labelWidth() const {
    return m_font && !m_label.empty() ? std::min(kLabelMaxW, m_font->measure(m_label).x * kLabelScale) : 0.f;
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

void PageIndicator::setEditing(bool editing) {
    if (editing == m_editing) return;
    const float bottom = m_rect.y + m_rect.height;
    m_editing = editing;
    if (!editing) m_maps.clear();
    m_geometryReady = false;
    updateGeometryFromContent();
    m_rect.y = bottom - m_rect.height;
}

void PageIndicator::setPageMaps(int columns, int rows,
                                std::vector<std::vector<MiniTile>> pages) {
    const bool resize = pages.size() != m_maps.size() && m_editing;
    const float bottom = m_rect.y + m_rect.height;
    m_mapColumns = std::max(1, columns);
    m_mapRows = std::max(1, rows);
    m_maps = std::move(pages);
    if (resize || (m_editing && !m_geometryReady)) {
        m_geometryReady = false;
        updateGeometryFromContent();
        m_rect.y = bottom - m_rect.height;
    }
}

float PageIndicator::miniWidth() const {
    const float count = static_cast<float>(std::max<std::size_t>(1, m_maps.size()));
    // Portrait is narrower than landscape: keep the pill inside the canvas.
    const float room = std::min(kStripMaxW, m_layoutWidth - 120.f);
    return std::clamp((room - (count - 1.f) * kMiniGap) / count, kMiniMinW, kMiniMaxW);
}

void PageIndicator::renderMaps(nxui::Renderer& ren) {
    const nxui::Rect cr = contentRect();
    const float op = m_opacity;
    const nxui::Color inactive = m_theme ? m_theme->pageIndicator : nxui::Color(1.f, 1.f, 1.f, 0.35f);
    const nxui::Color active = m_hasActiveColor
        ? m_activeColor
        : (m_theme ? m_theme->pageIndicatorActive : nxui::Color(1.f, 1.f, 1.f, 0.95f));
    const float w = miniWidth();
    const float h = w * 9.f / 16.f;
    const float step = w + kMiniGap;
    const float stripW = static_cast<float>(m_maps.size()) * step - kMiniGap;
    const float startX = cr.x + (cr.width - stripW) * 0.5f;
    const float y = cr.y + (cr.height - h) * 0.5f;
    const bool popping = m_popT < kDotPopDuration;
    const float popP = popping ? std::clamp(m_popT / kDotPopDuration, 0.f, 1.f) : 1.f;
    const float travel = 1.f - (1.f - popP) * (1.f - popP) * (1.f - popP);
    const float breath = 0.5f + 0.5f * std::sin(m_editT * 6.28318f * 1.4f);

    constexpr float kPad = 3.f;
    constexpr float kGap = 1.5f;
    const float cellW = (w - kPad * 2.f - kGap * (m_mapColumns - 1)) / m_mapColumns;
    const float cellH = (h - kPad * 2.f - kGap * (m_mapRows - 1)) / m_mapRows;

    auto drawMap = [&](int page, float x) {
        const bool current = page == m_current;
        const nxui::Rect frame{x, y, w, h};
        const nxui::Color tone = current ? active : inactive;
        ren.drawRoundedRect(frame, tone.withAlpha(tone.a * (current ? 0.22f : 0.18f) * op), 5.f);
        if (current) {
            ren.drawRoundedRectOutline(frame.expanded(2.f + 2.f * breath),
                active.withAlpha(active.a * (0.45f + 0.35f * breath) * op), 7.f, 2.f);
            for (const float side : {-1.f, 1.f}) {
                const float ax = x + w * 0.5f + side * (w * 0.5f + 9.f + 2.f * breath);
                const float cy = y + h * 0.5f;
                ren.drawTriangle({ax + side * 4.f, cy}, {ax - side * 1.f, cy - 4.f},
                                 {ax - side * 1.f, cy + 4.f}, active.withAlpha(active.a * op));
            }
        }
        for (const auto& tile : m_maps[static_cast<std::size_t>(page)]) {
            const nxui::Rect r{
                x + kPad + tile.column * (cellW + kGap),
                y + kPad + tile.row * (cellH + kGap),
                tile.columns * cellW + (tile.columns - 1) * kGap,
                tile.rows * cellH + (tile.rows - 1) * kGap};
            const float alpha = tile.widget ? 0.45f : tile.folder ? 0.7f : 1.f;
            ren.drawRoundedRect(r, tone.withAlpha(tone.a * alpha * op),
                                std::min(2.f, std::min(r.width, r.height) * 0.3f));
        }
    };
    // The moved page travels from where it was; it is drawn last, on top.
    for (int i = 0; i < static_cast<int>(m_maps.size()); ++i)
        if (i != m_current) drawMap(i, startX + i * step);
    if (m_current >= 0 && m_current < static_cast<int>(m_maps.size())) {
        const float from = popping ? static_cast<float>(m_previous) : static_cast<float>(m_current);
        drawMap(m_current, startX + (from + (m_current - from) * travel) * step);
    }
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
    if (m_total <= 1 && m_label.empty()) return;
    if (showingMaps()) {
        renderMaps(ren);
        return;
    }
    if (const float width = labelWidth(); width > 0.f) {
        const nxui::Vec2 size = m_font->measure(m_label);
        const float scale = width / size.x;
        const nxui::Color ink = m_theme ? m_theme->textPrimary : nxui::Color::white();
        ren.drawText(m_label, {cr.x, cr.y + (cr.height - size.y * scale) * 0.5f}, m_font,
                     ink.withAlpha(0.94f * m_opacity), scale);
        if (m_total <= 1) return;
        cr.x += width + kLabelGap;
        cr.width -= width + kLabelGap;
    }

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
    // The active dot travels from the page it left (eased like the pop).
    const float travel = 1.f - (1.f - popP) * (1.f - popP) * (1.f - popP);

    const float step = dotR * 2.f + gap;
    for (int i = 0; i < m_total; ++i) {
        float cx = startX + i * step + dotR;
        if (i == m_current && popping)
            cx = startX + (m_previous + (m_current - m_previous) * travel) * step + dotR;
        nxui::Color c = (i == m_current) ? active : inactive;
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
        const float r = i == m_current ? activeR : dotR;
        ren.drawCircle({cx, cy}, r, c.withAlpha(c.a * op), 16);
    }

}

nxui::Vec2 PageIndicator::computeContentSize() const {
    const float label = labelWidth();
    if (m_total <= 1) return {label, label > 0.f ? 8.f : 0.f};
    if (showingMaps()) {
        const float w = miniWidth();
        const float count = static_cast<float>(m_maps.size());
        // Room for the moved map's halo and arrows at either end.
        return {count * w + (count - 1.f) * kMiniGap + 28.f, w * 9.f / 16.f + 8.f};
    }

    constexpr float dotR = 4.f;
    constexpr float gap  = 14.f;

    float dotsW = m_total * dotR * 2.f + (m_total - 1) * gap;
    float dotsH = dotR * 2.f;
    return {dotsW + (label > 0.f ? label + kLabelGap : 0.f), dotsH};
}
