// The quick change of a game's shell: the game, large, over a strip with every
// shell and, below, every colour, in two lines. Nothing changes on HOME until A.
#include "ContextMenu.hpp"
#include "MaterialIcon.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <cstdlib>

namespace {
constexpr float kPad = 16.f, kNameHeight = 38.f, kCardHeight = 104.f, kDotLine = 44.f;
} // namespace

void ContextMenu::showShellPicker(ShellPicker picker) {
    hide(false);
    m_title.clear();
    m_touchSeen = false;
    m_shells = std::move(picker);
    const auto shape = std::find_if(m_shells->shells.begin(), m_shells->shells.end(),
                                    [this](const auto& s) { return s.first == m_shells->shell; });
    m_shellAt = shape == m_shells->shells.end() ? 0 : static_cast<int>(shape - m_shells->shells.begin());
    m_colors.clear();
    if (!m_shells->first.empty()) {
        m_colors = ColorPalette::withNamed(m_shells->first);
        m_colors.emplace_back(kMoreColors, nxui::I18n::instance().tr("palette.more", "More colors"));
    }
    setShellColor(m_shells->color);
    m_onColors = false;
    m_shellColumns = m_canvasW < m_canvasH ? 6 : 11;
    const float height = kPad * 2.f + kNameHeight + kCardHeight * shellLines()
        + (m_colors.empty() ? 0.f : kDotLine * 2.f);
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

// Its colour as it is now: on the list, or in its last place.
void ContextMenu::setShellColor(int color) {
    m_shells->color = color;
    if (m_colors.empty()) return;
    const int more = static_cast<int>(m_shells->first.size()) + ColorPalette::kBaseColors + ColorPalette::kVividColors;
    const auto at = std::find_if(m_colors.begin(), m_colors.end(), [color](const auto& c) { return c.first == color; });
    m_colorAt = static_cast<int>(at - m_colors.begin());
    if (m_colorAt <= more) return;
    m_colors.resize(static_cast<std::size_t>(more) + 1);
    m_colors.emplace_back(color, ColorPalette::nameOf({}, color));
    m_colorAt = more + 1;
}

void ContextMenu::openShellPalette() {
    const RowShape shell = m_shells->shells[static_cast<std::size_t>(m_shellAt)].first;
    ColorPalette::Request ask;
    ask.title = m_shells->shells[static_cast<std::size_t>(m_shellAt)].second;
    ask.first = m_shells->first;
    ask.value = m_shells->color;
    ask.set = [this](int color) { setShellColor(color); };
    ask.preview = [this, shell](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme&, float opacity) {
        m_shells->draw(ren, area, shell, m_shells->color, opacity);
    };
    ask.colorOf = [this, shell](int color) { return m_shells->colorOf(shell, color); };
    m_palette.open(std::move(ask), {0.f, 0.f, m_canvasW, m_canvasH});
    setAccessibilityLabel(m_palette.describe());
    if (m_onNavigate) m_onNavigate();
}

void ContextMenu::paletteDid(ColorPalette::Did did) {
    using Did = ColorPalette::Did;
    if (did == Did::Nothing) return;
    if (did == Did::Closed) setShellColor(m_shells->color); // from the way in to what it has
    setAccessibilityLabel(did == Did::Closed ? shellPickName() : m_palette.describe());
    if (m_onNavigate && did != Did::Slid) m_onNavigate();
}

std::string ContextMenu::shellPickName() const {
    const std::string& shell = m_shells->shells[static_cast<std::size_t>(m_shellAt)].second;
    return m_colors.empty() ? shell : shell + " · " + m_colors[static_cast<std::size_t>(m_colorAt)].second;
}

nxui::Rect ContextMenu::shellCardRect(int index) const {
    const float width = (m_rect.width - kPad * 2.f) / static_cast<float>(m_shellColumns);
    return {m_rect.x + kPad + width * static_cast<float>(index % m_shellColumns),
            m_rect.y + kPad + kNameHeight + kCardHeight * static_cast<float>(index / m_shellColumns),
            width, kCardHeight};
}

bool ContextMenu::colorIsLower(int index) const {
    const int lower = static_cast<int>(m_shells->first.size()) + ColorPalette::kBaseColors;
    return index >= lower && index <= lower + ColorPalette::kVividColors;
}

int ContextMenu::colorColumn(int index) const { // the vivid ones, under those of the same name
    if (colorIsLower(index)) return index - ColorPalette::kBaseColors;
    const int upper = static_cast<int>(m_shells->first.size()) + ColorPalette::kBaseColors;
    return index < upper ? index : index - ColorPalette::kVividColors - 1;
}

nxui::Rect ContextMenu::colorDotRect(int index) const {
    const float count = static_cast<float>(static_cast<int>(m_colors.size()) - ColorPalette::kVividColors - 1);
    const float width = std::min(50.f, (m_rect.width - kPad * 2.f) / count);
    return {m_rect.center().x + (static_cast<float>(colorColumn(index)) - count * 0.5f) * width,
            m_rect.bottom() - kPad + 4.f - kDotLine * (colorIsLower(index) ? 1.f : 2.f), width, kDotLine};
}

void ContextMenu::stepShell(int columns, int rows) {
    if (!m_active) return;
    const int shells = static_cast<int>(m_shells->shells.size());
    const int colors = static_cast<int>(m_colors.size());
    if (rows != 0 && m_onColors) {
        const bool lower = colorIsLower(m_colorAt);
        if (lower && rows > 0) return;
        if (!lower && rows < 0) {
            m_onColors = false; // back to the shape it was on
            setShellColor(m_shells->color);
        } else { // to the nearest of the other line
            const int column = colorColumn(m_colorAt);
            int nearest = -1;
            for (int i = 0; i < colors; ++i)
                if (colorIsLower(i) != lower && (nearest < 0
                        || std::abs(colorColumn(i) - column) < std::abs(colorColumn(nearest) - column)))
                    nearest = i;
            if (nearest < 0) return;
            m_colorAt = nearest;
        }
    } else if (rows != 0) {
        const int next = m_shellAt + rows * m_shellColumns;
        if (next < 0) return;
        if (next < shells) m_shellAt = next;
        else if (colors > 0) m_onColors = true;
        else return;
    } else if (m_onColors) { // around its line
        const bool lower = colorIsLower(m_colorAt);
        do m_colorAt = (m_colorAt + columns + colors) % colors;
        while (colorIsLower(m_colorAt) != lower);
    } else {
        m_shellAt = (m_shellAt + columns + shells) % shells;
    }
    if (m_onColors && m_colors[static_cast<std::size_t>(m_colorAt)].first != kMoreColors)
        m_shells->color = m_colors[static_cast<std::size_t>(m_colorAt)].first;
    setAccessibilityLabel(shellPickName());
    if (m_onNavigate) m_onNavigate();
}

void ContextMenu::keepShell() {
    if (m_onColors && m_colors[static_cast<std::size_t>(m_colorAt)].first == kMoreColors) {
        openShellPalette();
        return;
    }
    const auto choose = m_shells->onChoose;
    const RowShape shell = m_shells->shells[static_cast<std::size_t>(m_shellAt)].first;
    const int color = m_shells->color;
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
            if (colors && m_colors[static_cast<std::size_t>(i)].first == kMoreColors) {
                openShellPalette();
                return true;
            }
            if (colors) m_shells->color = m_colors[static_cast<std::size_t>(i)].first;
            setAccessibilityLabel(shellPickName());
            if (m_onNavigate) m_onNavigate();
            return true;
        }
        return false;
    };
    if (tapped(m_shells->shells.size(), [this](int i) { return shellCardRect(i); }, m_shellAt, false)
        || tapped(m_colors.size(), [this](int i) { return colorDotRect(i); }, m_colorAt, true))
        return;
    if (!m_rect.contains(x, y)) keepShell();
}

void ContextMenu::renderShellPicker(nxui::Renderer& ren, float reveal) {
    const nxui::Color primary = m_theme ? m_theme->textPrimary : nxui::Color::white();
    const nxui::Color accent = m_theme ? m_theme->cursorNormal : nxui::Color(0.35f, 0.75f, 1.f, 1.f);
    const auto& shells = m_shells->shells;
    const RowShape shell = shells[static_cast<std::size_t>(m_shellAt)].first;
    const int color = m_shells->color;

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
    for (int i = 0; i < static_cast<int>(m_colors.size()); ++i) {
        const int value = m_colors[static_cast<std::size_t>(i)].first;
        const nxui::Rect dot = colorDotRect(i);
        const float side = std::min(dot.width, dot.height) * 0.66f;
        const nxui::Vec2 mid = dot.center();
        const nxui::Rect swatch{mid.x - side * 0.5f, mid.y - side * 0.5f, side, side};
        if (value == kMoreColors)
            switchu::material::drawCentered(ren, m_iconFont, 0xE40Au, mid, primary.withAlpha(reveal), side); // palette
        else
            ColorPalette::drawSwatch(ren, swatch, m_shells->colorOf(shell, value), value == color, m_theme,
                                     reveal);
        if (i == m_colorAt && m_onColors)
            ren.drawRoundedRectOutline(swatch.expanded(5.f), accent.withAlpha(reveal), side * 0.28f + 5.f, 2.5f);
    }
    if (m_palette.visible()) {
        ren.drawRect({0.f, 0.f, m_canvasW, m_canvasH}, nxui::Color(0.02f, 0.03f, 0.05f, 0.55f * reveal * m_palette.reveal()));
        m_palette.render(ren, {0.f, 0.f, m_canvasW, m_canvasH}, {m_font, m_smallFont, m_iconFont, m_theme}, reveal);
        if (m_palette.isOpen())
            ren.drawRoundedRectOutline(m_palette.focusRect(), accent.withAlpha(reveal), 14.f, 2.5f);
    }
}
