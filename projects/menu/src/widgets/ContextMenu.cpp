#include "ContextMenu.hpp"
#include "MaterialIcon.hpp"

#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <cmath>

ContextMenu::ContextMenu() {
    setVisible(false);
    setFocusable(true);
    setFrameworkTouchEnabled(false);
    setTag("context_menu");
    setCornerRadius(20.f);
    setLiquidGlassEnabled(false);
    setForceLiquidGlass(false);
    setLiquidGlassShaderEnabled(false);
    setBlurEnabled(false);
    setPanelOpacity(0.96f);

    // A list has nothing sideways; the pickers step columns.
    const auto onDirection = [this](nxui::FocusDirection direction, int columns, int rows) {
        addDirectionAction(direction, [this, columns, rows]() {
            if (m_palette.isOpen()) paletteDid(m_palette.step(columns, rows));
            else if (m_gridPicker) stepGrid(columns, rows);
            else if (rows != 0) moveSelection(rows);
        });
    };
    onDirection(nxui::FocusDirection::UP, 0, -1);
    onDirection(nxui::FocusDirection::DOWN, 0, 1);
    onDirection(nxui::FocusDirection::LEFT, -1, 0);
    onDirection(nxui::FocusDirection::RIGHT, 1, 0);
    addAction(static_cast<std::uint64_t>(nxui::Button::A),
              [this]() { activateSelected(); });
    addAction(static_cast<std::uint64_t>(nxui::Button::B),
              [this]() { cancel(); });
    addAction(static_cast<std::uint64_t>(nxui::Button::Minus),
              [this]() { if (m_palette.canApplyAll()) paletteDid(ColorPalette::Did::All); else followGrid(); });
    addAction(static_cast<std::uint64_t>(nxui::Button::X),
              [this]() { if (m_palette.isOpen()) paletteDid(m_palette.remove()); });
    addAction(static_cast<std::uint64_t>(nxui::Button::Y),
              [this]() { if (m_palette.canChangeArt()) paletteDid(ColorPalette::Did::Art); });
    addAction(static_cast<std::uint64_t>(nxui::Button::Plus),
              [this]() { if (m_palette.openBars()) paletteDid(ColorPalette::Did::Changed); });
}

int ContextMenu::firstEnabled(int preferred) const {
    if (m_items.empty()) return -1;
    preferred = std::clamp(preferred, 0, static_cast<int>(m_items.size()) - 1);
    if (m_items[static_cast<std::size_t>(preferred)].enabled) return preferred;
    for (int distance = 1; distance < static_cast<int>(m_items.size()); ++distance) {
        const int after = preferred + distance;
        if (after < static_cast<int>(m_items.size()) &&
            m_items[static_cast<std::size_t>(after)].enabled)
            return after;
        const int before = preferred - distance;
        if (before >= 0 && m_items[static_cast<std::size_t>(before)].enabled)
            return before;
    }
    return -1;
}

void ContextMenu::show(const nxui::Rect& anchor, std::string title,
                       std::vector<Item> items, int selected,
                       VoidCallback onCancel) {
    const bool refresh = m_active && !m_gridPicker && !m_palette.isOpen() && title == m_title;
    m_title = std::move(title);
    m_items = std::move(items);
    m_touchSeen = false;
    m_selected = firstEnabled(selected);
    if (!refresh) m_scroll = 0;
    m_visibleItems = std::min(kMaximumVisibleItems,
                              static_cast<int>(m_items.size()));
    m_onCancel = std::move(onCancel);
    m_touchItem = -1;
    m_touchWasSelected = false;
    m_gridPicker = false;
    m_onGridChange = {};
    m_onStop = {};
    m_pickWait = 0.f;
    m_palette.close(false);

    const float titleBand = m_title.empty() ? 0.f : kTitleHeight + kItemGap;
    place(anchor, kPanelPadding * 2.f + titleBand
        + m_visibleItems * kItemHeight
        + std::max(0, m_visibleItems - 1) * kItemGap, !refresh);
    setAccessibilityHint("Up and down to choose. A to confirm. B to close.");
    keepSelectedVisible();
}

void ContextMenu::showGridPicker(const nxui::Rect& anchor, std::string title,
                                 int columns, int rows,
                                 std::function<void(int, int)> onChange) {
    m_title = std::move(title);
    m_touchSeen = false;
    m_items.clear();
    m_selected = -1;
    m_scroll = 0;
    m_visibleItems = 0;
    m_onCancel = {};
    m_onStop = {};
    m_touchItem = -1;
    m_touchWasSelected = false;
    m_gridPicker = true;
    m_palette.close(false);
    m_pickColumns = m_pickStartColumns = std::clamp(columns, 1, kPickMaxColumns);
    m_pickRows = m_pickStartRows = std::clamp(rows, 1, kPickMaxRows);
    m_onGridChange = std::move(onChange);
    m_pickAllowed = {};
    m_pickFollowColumns = m_pickFollowRows = 0;
    m_pickFollowing = m_pickStartFollowing = false;
    m_pickFollowLabel.clear();
    const float titleBand = m_title.empty() ? 0.f : kTitleHeight + kItemGap;
    place(anchor, kPanelPadding * 2.f + titleBand + kPickLabelHeight
        + kPickArrow * 2.f + kPickScreenH);
    setAccessibilityHint("Left and right change columns, up and down rows. "
                         "A to keep. B to cancel.");
}

void ContextMenu::place(const nxui::Rect& anchor, float panelHeight, bool animate) {
    constexpr float kScreenPadding = 18.f;
    const bool values = std::any_of(m_items.begin(), m_items.end(),
                                    [](const Item& item) { return !item.value.empty(); });
    const float panelWidth = values ? kValuePanelWidth : kPanelWidth;
    constexpr float kAnchorGap = 16.f;
    const float rightX = anchor.x + anchor.width + kAnchorGap;
    const float leftX = anchor.x - kAnchorGap - panelWidth;
    const bool fitsRight = rightX + panelWidth <= m_canvasW - kScreenPadding;
    float x = fitsRight ? rightX : leftX;
    x = std::clamp(x, kScreenPadding, m_canvasW - kScreenPadding - panelWidth);
    float y = anchor.y + anchor.height * 0.5f - panelHeight * 0.5f;
    y = std::clamp(y, kScreenPadding, m_canvasH - kScreenPadding - panelHeight);
    setRect({x, y, panelWidth, panelHeight});

    if (m_theme) {
        setBaseColor(m_theme->panelBase.withAlpha(
            m_theme->mode == nxui::ThemeMode::Dark ? 0.96f : 0.98f));
        setBorderColor(m_theme->panelBorder.withAlpha(0.52f));
        setHighlightColor(m_theme->panelHighlight.withAlpha(0.14f));
    }
    setAccessibilityLabel(m_title.empty() ? "Menu" : m_title);
    setAccessibilityRole("menu");
    if (animate) {
        m_reveal.setImmediate(0.86f);
        m_reveal.set(1.f, 0.16f, nxui::Easing::outBack);
    }
    m_active = true;
    setVisible(true);
}

// Over the hints.
nxui::Rect ContextMenu::lookRoom() const { return {0.f, 0.f, m_canvasW, m_canvasH - 24.f}; }

void ContextMenu::showLook(ColorPalette::Request request, std::function<void(int, int)> keep) {
    hide(false);
    m_title.clear();
    place({}, 0.f, false);
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
    m_keepLook = std::move(keep);
    m_palette.open(std::move(request), lookRoom());
    setAccessibilityLabel(m_palette.describe());
    setAccessibilityHint("Left and right to choose, up and down between shapes and colors; over them, its buttons. "
                         "A to keep. B to cancel. Plus to create a color.");
}

void ContextMenu::paletteDid(ColorPalette::Did did) {
    using Did = ColorPalette::Did;
    if (did == Did::Nothing) return;
    if (did == Did::Art || did == Did::All) { // it opens what is needed, with what was chosen so far
        const auto& look = *m_palette.request().look;
        const auto change = did == Did::Art ? look.changeArt : look.applyAll;
        const int shape = m_palette.shape(), color = m_palette.value();
        if (m_onActivate) m_onActivate();
        hide();
        change(shape, color);
        return;
    }
    if (did == Did::Closed) {
        const auto keep = std::move(m_keepLook);
        const int shape = m_palette.shape(), color = m_palette.value();
        if (m_onActivate) m_onActivate();
        hide(); // first: it may build HOME's tiles again
        if (keep) keep(shape, color);
        return;
    }
    setAccessibilityLabel(m_palette.describe());
    if (m_onNavigate && did != Did::Slid) m_onNavigate();
}

void ContextMenu::applyPick() {
    if (m_pickWait <= 0.f) return;
    m_pickWait = 0.f;
    // Copy: the callback may hide this menu, which clears the member.
    if (auto onChange = m_onGridChange) onChange(m_pickColumns, m_pickRows);
    else if (auto preview = m_onStop) preview(m_selected);
}

void ContextMenu::hide(bool notify) {
    if (!m_active && !isVisible()) return;
    applyPick();
    m_active = false;
    m_palette.close(false);
    setVisible(false);
    m_items.clear();
    m_onCancel = {};
    m_gridPicker = false;
    m_onGridChange = {};
    m_onStop = {};
    m_pickAllowed = {};
    m_pickFollowColumns = 0;
    if (notify && m_onClose) m_onClose();
}

void ContextMenu::moveSelection(int direction) {
    if (!m_active || m_items.empty() || m_selected < 0) return;
    const int count = static_cast<int>(m_items.size());
    int next = m_selected;
    for (int tries = 0; tries < count; ++tries) {
        next = (next + direction + count) % count;
        if (m_items[static_cast<std::size_t>(next)].enabled) {
            m_selected = next;
            keepSelectedVisible();
            if (m_onStop) m_pickWait = 0.2f;
            if (m_onNavigate) m_onNavigate();
            return;
        }
    }
}

void ContextMenu::setGridPickerFollow(int columns, int rows, bool following,
                                      std::string label) {
    if (!m_gridPicker) return;
    m_pickFollowColumns = std::clamp(columns, 1, kPickMaxColumns);
    m_pickFollowRows = std::clamp(rows, 1, kPickMaxRows);
    m_pickFollowing = m_pickStartFollowing = following;
    m_pickFollowLabel = std::move(label);
}

void ContextMenu::followGrid() {
    if (!m_active || !m_gridPicker || m_pickFollowColumns <= 0 || m_pickFollowing) return;
    m_pickFollowing = true;
    m_pickColumns = m_pickFollowColumns;
    m_pickRows = m_pickFollowRows;
    m_pickWait = 0.f;
    if (m_onNavigate) m_onNavigate();
    // Copy: the callback may hide this menu, which clears the member.
    if (auto onChange = m_onGridChange) onChange(0, 0);
}

void ContextMenu::stepGrid(int columns, int rows) {
    if (!m_active || !m_gridPicker) return;
    const int nextColumns = std::clamp(m_pickColumns + columns, 1, kPickMaxColumns);
    const int nextRows = std::clamp(m_pickRows + rows, 1, kPickMaxRows);
    if (nextColumns == m_pickColumns && nextRows == m_pickRows) return;
    if (m_pickAllowed && !m_pickAllowed(nextColumns, nextRows)) return;
    m_pickFollowing = false;
    m_pickColumns = nextColumns;
    m_pickRows = nextRows;
    if (m_onNavigate) m_onNavigate();
    m_pickWait = 0.2f;
}

void ContextMenu::activateSelected() {
    if (m_palette.isOpen()) {
        paletteDid(m_palette.press());
        return;
    }
    if (m_active && m_gridPicker) {
        if (m_onActivate) m_onActivate();
        hide();
        return;
    }
    if (!m_active || m_selected < 0 ||
        m_selected >= static_cast<int>(m_items.size())) return;
    Item item = m_items[static_cast<std::size_t>(m_selected)];
    if (!item.enabled) return;
    if (m_onActivate) m_onActivate();
    if (item.onPress) item.onPress();
}

void ContextMenu::cancel() {
    if (!m_active) return;
    if (m_palette.back()) { // from the bars
        paletteDid(ColorPalette::Did::Changed);
        return;
    }
    if (m_gridPicker && (m_pickColumns != m_pickStartColumns ||
                         m_pickRows != m_pickStartRows ||
                         m_pickFollowing != m_pickStartFollowing)) {
        auto onChange = m_onGridChange;
        m_pickWait = 0.f;
        m_pickColumns = m_pickStartColumns;
        m_pickRows = m_pickStartRows;
        m_pickFollowing = m_pickStartFollowing;
        if (onChange) {
            if (m_pickStartFollowing) onChange(0, 0);
            else onChange(m_pickColumns, m_pickRows);
        }
    }
    if (auto preview = m_onStop) {
        m_pickWait = 0.f;
        preview(m_stopFirst);
    }
    auto callback = std::move(m_onCancel);
    hide();
    if (callback) callback();
}

void ContextMenu::keepSelectedVisible() {
    if (m_selected < 0) return;
    if (m_selected < m_scroll) m_scroll = m_selected;
    if (m_selected >= m_scroll + m_visibleItems)
        m_scroll = m_selected - m_visibleItems + 1;
    m_scroll = std::clamp(m_scroll, 0,
        std::max(0, static_cast<int>(m_items.size()) - m_visibleItems));
}

nxui::Rect ContextMenu::itemRect(int visibleIndex) const {
    const float titleBand = m_title.empty() ? 0.f : kTitleHeight + kItemGap;
    return {m_rect.x + kPanelPadding,
            m_rect.y + kPanelPadding + titleBand
                + visibleIndex * (kItemHeight + kItemGap),
            m_rect.width - kPanelPadding * 2.f,
            kItemHeight};
}

void ContextMenu::handleTouch(nxui::Input& input) {
    if (!m_active) return;
    if (m_palette.isOpen()) {
        paletteDid(m_palette.touch(input));
        return;
    }
    // A release with no press seen is the touch that opened the menu (a
    // long press, a tap on the item that led here): not a tap on it.
    if (input.touchDown()) m_touchSeen = true;
    if (input.touchUp() && !m_touchSeen) return;
    if (input.touchUp()) m_touchSeen = false;
    if (m_gridPicker) {
        // Tap an arrow to step, the mini screen or outside the panel to keep.
        if (!input.touchUp()) return;
        const float dx = input.touchDeltaX();
        const float dy = input.touchDeltaY();
        if (dx * dx + dy * dy > 400.f) return;
        const float x = input.touchX();
        const float y = input.touchY();
        const nxui::Rect screen = gridScreenRect();
        if (!m_rect.contains(x, y) || screen.contains(x, y)) {
            activateSelected();
        } else if (y >= screen.y && y <= screen.y + screen.height) {
            stepGrid(x < screen.x ? -1 : 1, 0);
        } else if (x >= screen.x && x <= screen.x + screen.width) {
            stepGrid(0, y < screen.y ? -1 : 1);
        }
        return;
    }
    if (input.touchDown()) {
        m_touchItem = -1;
        m_touchWasSelected = false;
        for (int visible = 0; visible < m_visibleItems; ++visible) {
            if (itemRect(visible).expanded(5.f).contains(input.touchX(), input.touchY())) {
                m_touchItem = m_scroll + visible;
                m_touchWasSelected = m_touchItem == m_selected;
                break;
            }
        }
    }
    if (!input.touchUp()) return;
    const float dx = input.touchDeltaX();
    const float dy = input.touchDeltaY();
    if (dx * dx + dy * dy <= 400.f) {
        if (m_touchItem >= 0 && m_touchItem < static_cast<int>(m_items.size()) &&
            m_items[static_cast<std::size_t>(m_touchItem)].enabled) {
            if (m_touchWasSelected) {
                activateSelected();
            } else {
                m_selected = m_touchItem;
                keepSelectedVisible();
                if (m_onStop) m_pickWait = 0.2f;
                if (m_onNavigate) m_onNavigate();
            }
        } else if (!m_rect.contains(input.touchX(), input.touchY())) {
            cancel();
        }
    }
    m_touchItem = -1;
    m_touchWasSelected = false;
}

void ContextMenu::update(float dt) {
    if (!m_active) return;
    m_reveal.update(dt);
    m_palette.update(dt);
    if (m_pickWait > dt) m_pickWait -= dt;
    else applyPick();
    nxui::GlassWidget::update(dt);
}

void ContextMenu::render(nxui::Renderer& renderer) {
    if (!m_active || !isVisible()) return;
    const float reveal = std::clamp(m_reveal.value(), 0.f, 1.f);
    if (m_palette.isOpen()) {
        const nxui::Rect canvas{0.f, 0.f, m_canvasW, m_canvasH};
        renderer.drawRect(canvas, nxui::Color(0.02f, 0.04f, 0.06f, 0.62f * m_palette.reveal()));
        renderer.gpuMark(2);
        m_palette.render(renderer, lookRoom(), {m_font, m_smallFont, m_iconFont, m_theme}, 1.f);
        renderer.gpuMark(3);
        if (m_theme)
            renderer.drawRoundedRectOutline(m_palette.focusRect(), m_theme->cursorNormal.withAlpha(m_palette.reveal()), 14.f, 2.5f);
        return;
    }
    const nxui::Rect saved = rect();
    const float width = saved.width * reveal;
    const float height = saved.height * reveal;
    setRect({saved.x + (saved.width - width) * 0.5f,
             saved.y + (saved.height - height) * 0.5f,
             width, height});
    nxui::GlassWidget::render(renderer);
    setRect(saved);

    const nxui::Color primary = m_theme ? m_theme->textPrimary : nxui::Color::white();
    const nxui::Color secondary = m_theme ? m_theme->textSecondary
        : nxui::Color(0.78f, 0.82f, 0.88f, 1.f);
    const nxui::Color accent = m_theme ? m_theme->cursorNormal
        : nxui::Color(0.35f, 0.75f, 1.f, 1.f);
    if (!m_title.empty() && m_font) {
        renderer.drawText(m_title,
            {saved.x + kPanelPadding + 6.f, saved.y + kPanelPadding + 2.f},
            m_font, primary.withAlpha(reveal), 0.72f);
    }
    if (m_gridPicker) {
        renderGridPicker(renderer, reveal);
        return;
    }

    const bool light = m_theme && m_theme->mode == nxui::ThemeMode::Light;
    const nxui::Color danger = light ? nxui::Color(0.80f, 0.16f, 0.19f, 1.f)
                                     : nxui::Color(1.f, 0.45f, 0.45f, 1.f);
    // One icon in the list lines every label up after it.
    const bool icons = std::any_of(m_items.begin(), m_items.end(),
                                   [](const Item& item) { return item.glyph != 0; });
    nxui::Font* itemFont = m_smallFont ? m_smallFont : m_font;
    if (reveal < 0.999f) // still growing: a few new strings a frame, not all on the first
        nxui::Font::s_newTextBudget = 4;
    for (int visible = 0; visible < m_visibleItems; ++visible) {
        const int index = m_scroll + visible;
        if (index >= static_cast<int>(m_items.size())) break;
        const auto& item = m_items[static_cast<std::size_t>(index)];
        const nxui::Rect row = itemRect(visible);
        if (index == m_selected) {
            renderer.drawRoundedRect(row,
                accent.withAlpha(0.18f * reveal), 13.f);
            renderer.drawRoundedRectOutline(row,
                accent.withAlpha(0.92f * reveal), 13.f, 2.f);
        }
        if (item.newGroup && visible > 0)
            renderer.drawRect({row.x + 8.f, row.y - kItemGap * 0.5f - 0.5f, row.width - 16.f, 1.f},
                              secondary.withAlpha(0.28f * reveal));
        if (itemFont) {
            const nxui::Color ink = !item.enabled ? secondary.withAlpha(0.42f * reveal)
                                  : (item.destructive ? danger : primary).withAlpha(reveal);
            float left = row.x + 12.f, right = row.right() - 12.f;
            switchu::material::drawCentered(renderer, m_iconFont, item.glyph,
                {left + 11.f, row.y + row.height * 0.5f}, ink, 22.f);
            if (icons) left += 32.f;
            const auto draw = [&](const std::string& text, float size, float width, bool atRight,
                                  const nxui::Color& color) {
                const nxui::Vec2 measure = itemFont->measure(text);
                float scale = size;
                if (measure.x > 0.f) scale = std::min(scale, width / measure.x);
                scale = std::max(0.55f, scale);
                renderer.drawText(text, {atRight ? right - measure.x * scale : left,
                                         row.y + (row.height - measure.y * scale) * 0.5f},
                                  itemFont, color, scale);
                return measure.x * scale;
            };
            if (!item.value.empty())
                right -= draw(item.value, 0.8f, (right - left) * 0.5f, true,
                              item.enabled ? secondary.withAlpha(reveal) : ink) + 10.f;
            draw(item.label, 0.88f, right - left, false, ink);
        }
    }

    if (itemFont && m_scroll > 0)
        renderer.drawText("▲", {saved.x + saved.width - 31.f, saved.y + 8.f},
                          itemFont, secondary.withAlpha(reveal), 0.6f);
    if (itemFont && m_scroll + m_visibleItems < static_cast<int>(m_items.size()))
        renderer.drawText("▼", {saved.x + saved.width - 31.f,
                                  saved.y + saved.height - 25.f},
                          itemFont, secondary.withAlpha(reveal), 0.6f);
    nxui::Font::s_newTextBudget = -1;
}

// The mini screen: HOME's grid shape at a glance. Cells are square and as big
// as the shape allows, so more columns or rows visibly means smaller icons.
nxui::Rect ContextMenu::gridScreenRect() const {
    const float titleBand = m_title.empty() ? 0.f : kTitleHeight + kItemGap;
    return {m_rect.x + (m_rect.width - kPickScreenW) * 0.5f,
            m_rect.y + kPanelPadding + titleBand + kPickLabelHeight + kPickArrow,
            kPickScreenW, kPickScreenH};
}

void ContextMenu::renderGridPicker(nxui::Renderer& renderer, float reveal) {
    const nxui::Color primary = m_theme ? m_theme->textPrimary : nxui::Color::white();
    const nxui::Color secondary = m_theme ? m_theme->textSecondary
        : nxui::Color(0.78f, 0.82f, 0.88f, 1.f);
    const nxui::Color accent = m_theme ? m_theme->cursorNormal
        : nxui::Color(0.35f, 0.75f, 1.f, 1.f);
    const nxui::Rect screen = gridScreenRect();

    if (m_font) {
        std::string label = std::to_string(m_pickColumns) + " × "
            + std::to_string(m_pickRows);
        if (m_pickFollowing && !m_pickFollowLabel.empty())
            label += " · " + m_pickFollowLabel;
        const nxui::Vec2 size = m_font->measure(label);
        const float kScale = size.x > 0.f
            ? std::min(1.1f, (m_rect.width - kPanelPadding * 2.f) / size.x) : 1.1f;
        renderer.drawText(label,
            {m_rect.x + (m_rect.width - size.x * kScale) * 0.5f,
             screen.y - kPickArrow - kPickLabelHeight
                 + (kPickLabelHeight - size.y * kScale) * 0.5f},
            m_font, primary.withAlpha(reveal), kScale);
    }

    renderer.drawRoundedRect(screen, secondary.withAlpha(0.12f * reveal), 10.f);
    renderer.drawRoundedRectOutline(screen, secondary.withAlpha(0.35f * reveal), 10.f, 1.5f);
    const float gap = kPickGap;
    const float cell = std::min(
        (screen.width - gap * static_cast<float>(m_pickColumns + 1))
            / static_cast<float>(m_pickColumns),
        (screen.height - gap * static_cast<float>(m_pickRows + 1))
            / static_cast<float>(m_pickRows));
    const float blockW = cell * m_pickColumns + gap * (m_pickColumns - 1);
    const float blockH = cell * m_pickRows + gap * (m_pickRows - 1);
    const float left = screen.x + (screen.width - blockW) * 0.5f;
    const float top = screen.y + (screen.height - blockH) * 0.5f;
    const float radius = std::max(2.f, cell * 0.22f);
    for (int row = 0; row < m_pickRows; ++row)
        for (int column = 0; column < m_pickColumns; ++column)
            renderer.drawRoundedRect(
                {left + column * (cell + gap), top + row * (cell + gap), cell, cell},
                accent.withAlpha(0.85f * reveal), radius);

    // Arrows on the four sides; one that cannot step any further is faint.
    auto canStep = [&](int dc, int dr) {
        const int c = m_pickColumns + dc;
        const int r = m_pickRows + dr;
        return c >= 1 && c <= kPickMaxColumns && r >= 1 && r <= kPickMaxRows &&
               (!m_pickAllowed || m_pickAllowed(c, r));
    };
    auto arrowColor = [&](bool can) {
        return (can ? primary : secondary).withAlpha((can ? 0.9f : 0.22f) * reveal);
    };
    constexpr float kHalf = 7.f;
    const float midX = screen.x + screen.width * 0.5f;
    const float midY = screen.y + screen.height * 0.5f;
    const float upY = screen.y - kPickArrow * 0.5f;
    const float downY = screen.y + screen.height + kPickArrow * 0.5f;
    const float leftX = screen.x - kPickArrow * 0.5f - 4.f;
    const float rightX = screen.x + screen.width + kPickArrow * 0.5f + 4.f;
    renderer.drawTriangle({midX - kHalf, upY + kHalf * 0.6f}, {midX + kHalf, upY + kHalf * 0.6f},
                          {midX, upY - kHalf * 0.6f}, arrowColor(canStep(0, -1)));
    renderer.drawTriangle({midX - kHalf, downY - kHalf * 0.6f}, {midX, downY + kHalf * 0.6f},
                          {midX + kHalf, downY - kHalf * 0.6f}, arrowColor(canStep(0, 1)));
    renderer.drawTriangle({leftX + kHalf * 0.6f, midY - kHalf}, {leftX + kHalf * 0.6f, midY + kHalf},
                          {leftX - kHalf * 0.6f, midY}, arrowColor(canStep(-1, 0)));
    renderer.drawTriangle({rightX - kHalf * 0.6f, midY - kHalf}, {rightX + kHalf * 0.6f, midY},
                          {rightX - kHalf * 0.6f, midY + kHalf}, arrowColor(canStep(1, 0)));
}
