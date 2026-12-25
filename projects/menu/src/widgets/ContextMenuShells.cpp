// The quick change of a game's shell: the game, large, over a strip with every
// shell and, below, every colour. Nothing changes on HOME until A.
#include "ContextMenu.hpp"

#include <nxui/core/Renderer.hpp>

#include <algorithm>

namespace {
constexpr float kPad = 16.f, kNameHeight = 38.f, kCardHeight = 104.f, kDotsHeight = 50.f;
} // namespace

void ContextMenu::showShellPicker(ShellPicker picker) {
    hide(false);
    m_title.clear();
    m_touchSeen = false;
    m_shells = std::move(picker);
    const auto shape = std::find_if(m_shells->shells.begin(), m_shells->shells.end(),
                                    [this](const auto& s) { return s.first == m_shells->shell; });
    m_shellAt = shape == m_shells->shells.end() ? 0 : static_cast<int>(shape - m_shells->shells.begin());
    const auto color = std::find_if(m_shells->colors.begin(), m_shells->colors.end(),
                                    [this](const auto& c) { return c.first == m_shells->color; });
    m_colorAt = color == m_shells->colors.end() ? 0 : static_cast<int>(color - m_shells->colors.begin());
    m_onColors = false;
    m_shellColumns = m_canvasW < m_canvasH ? 5 : 10;
    const float height = kPad * 2.f + kNameHeight + kCardHeight * shellLines() + kDotsHeight;
    place({}, height);
    const float width = std::min(1140.f, m_canvasW - 40.f);
    setRect({(m_canvasW - width) * 0.5f, m_canvasH - 64.f - height, width, height});
    setAccessibilityLabel(shellPickName());
    setAccessibilityHint("Left and right to choose, up and down between shapes and colors. "
                         "A to keep. B to cancel.");
}

int ContextMenu::shellLines() const {
    return (static_cast<int>(m_shells->shells.size()) + m_shellColumns - 1) / m_shellColumns;
}

std::string ContextMenu::shellPickName() const {
    return m_shells->shells[static_cast<std::size_t>(m_shellAt)].second + " · "
        + m_shells->colors[static_cast<std::size_t>(m_colorAt)].second;
}

nxui::Rect ContextMenu::shellCardRect(int index) const {
    const float width = (m_rect.width - kPad * 2.f) / static_cast<float>(m_shellColumns);
    return {m_rect.x + kPad + width * static_cast<float>(index % m_shellColumns),
            m_rect.y + kPad + kNameHeight + kCardHeight * static_cast<float>(index / m_shellColumns),
            width, kCardHeight};
}

nxui::Rect ContextMenu::colorDotRect(int index) const {
    const float count = static_cast<float>(m_shells->colors.size());
    const float size = std::min(46.f, (m_rect.width - kPad * 2.f) / count);
    return {m_rect.center().x + (static_cast<float>(index) - count * 0.5f) * size,
            m_rect.bottom() - kPad - kDotsHeight * 0.5f - size * 0.5f + 4.f, size, size};
}

void ContextMenu::stepShell(int columns, int rows) {
    if (!m_active) return;
    const int shells = static_cast<int>(m_shells->shells.size());
    if (rows != 0) {
        const int next = m_shellAt + rows * m_shellColumns;
        if (m_onColors ? rows > 0 : rows < 0 && next < 0) return;
        if (m_onColors) m_onColors = false; // back to the shape it was on
        else if (next < shells) m_shellAt = next;
        else m_onColors = true;
    } else {
        int& at = m_onColors ? m_colorAt : m_shellAt;
        const int count = m_onColors ? static_cast<int>(m_shells->colors.size()) : shells;
        at = (at + columns + count) % count;
    }
    setAccessibilityLabel(shellPickName());
    if (m_onNavigate) m_onNavigate();
}

void ContextMenu::keepShell() {
    const auto choose = m_shells->onChoose;
    const RowShape shell = m_shells->shells[static_cast<std::size_t>(m_shellAt)].first;
    const int color = m_shells->colors[static_cast<std::size_t>(m_colorAt)].first;
    if (m_onActivate) m_onActivate();
    hide(); // first: choosing may build HOME's tiles again
    if (choose) choose(shell, color);
}

// Tap a shape or a colour to see it; the game, or anywhere else, to keep it.
void ContextMenu::tapShell(float x, float y) {
    const auto tapped = [&](std::size_t count, auto rectOf, int& at, bool colors) {
        for (int i = 0; i < static_cast<int>(count); ++i) {
            if (!rectOf(i).contains(x, y)) continue;
            at = i;
            m_onColors = colors;
            setAccessibilityLabel(shellPickName());
            if (m_onNavigate) m_onNavigate();
            return true;
        }
        return false;
    };
    if (tapped(m_shells->shells.size(), [this](int i) { return shellCardRect(i); }, m_shellAt, false)
        || tapped(m_shells->colors.size(), [this](int i) { return colorDotRect(i); }, m_colorAt, true))
        return;
    if (!m_rect.contains(x, y)) keepShell();
}

void ContextMenu::renderShellPicker(nxui::Renderer& ren, float reveal) {
    const nxui::Color primary = m_theme ? m_theme->textPrimary : nxui::Color::white();
    const nxui::Color accent = m_theme ? m_theme->cursorNormal : nxui::Color(0.35f, 0.75f, 1.f, 1.f);
    const auto& shells = m_shells->shells;
    const auto& colors = m_shells->colors;
    const RowShape shell = shells[static_cast<std::size_t>(m_shellAt)].first;
    const int color = colors[static_cast<std::size_t>(m_colorAt)].first;

    const float top = 34.f, room = m_rect.y - 24.f - top;
    m_shells->draw(ren, {m_canvasW * 0.5f - 220.f, top, 440.f, room}, shell, color, reveal);

    if (m_font) {
        const std::string name = shellPickName();
        const nxui::Vec2 size = m_font->measure(name);
        const float scale = std::min(0.86f, (m_rect.width - kPad * 2.f) / std::max(1.f, size.x));
        ren.drawText(name, {m_rect.center().x - size.x * scale * 0.5f, m_rect.y + kPad - 2.f},
                     m_font, primary.withAlpha(reveal), scale);
    }
    // The line the D-pad is on has the bright frame.
    for (int i = 0; i < static_cast<int>(shells.size()); ++i) {
        const nxui::Rect card = shellCardRect(i);
        if (i == m_shellAt) {
            const nxui::Rect frame = card.shrunk(4.f);
            ren.drawRoundedRect(frame, accent.withAlpha((m_onColors ? 0.10f : 0.20f) * reveal), 14.f);
            ren.drawRoundedRectOutline(frame, accent.withAlpha((m_onColors ? 0.40f : 1.f) * reveal), 14.f, 2.5f);
        }
        m_shells->draw(ren, card.shrunk(12.f), shells[static_cast<std::size_t>(i)].first, color, reveal);
    }
    for (int i = 0; i < static_cast<int>(colors.size()); ++i) {
        const nxui::Rect dot = colorDotRect(i);
        const nxui::Vec2 mid = dot.center();
        const float radius = dot.width * 0.30f;
        ren.drawCircle(mid, radius + 1.2f, primary.withAlpha(0.35f * reveal));
        ren.drawCircle(mid, radius, m_shells->colorOf(shell, colors[static_cast<std::size_t>(i)].first).withAlpha(reveal));
        if (i == m_colorAt) {
            const nxui::Rect ring{mid.x - radius - 5.f, mid.y - radius - 5.f, radius * 2.f + 10.f, radius * 2.f + 10.f};
            ren.drawRoundedRectOutline(ring, (m_onColors ? accent : primary).withAlpha((m_onColors ? 1.f : 0.6f) * reveal),
                                       radius + 5.f, 2.5f);
        }
    }
}
