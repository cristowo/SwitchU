#include "IconGrid.hpp"
#include "GlossyIcon.hpp"
#include "GridNavigation.hpp"
#include "core/Loop.hpp"
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>
#include <limits>


IconGrid::IconGrid() {}

namespace {

float clamp01(float v) {
    return std::clamp(v, 0.f, 1.f);
}

} // namespace

void IconGrid::setup(std::vector<std::shared_ptr<GlossyIcon>> icons,
                     int cols, int rows,
                     float cellW, float cellH,
                     float padX, float padY)
{
    m_allIcons = std::move(icons);
    reconfigureLayout(cols, rows, cellW, cellH, padX, padY);
}

void IconGrid::setLayoutMode(AppLayoutMode mode, bool animate) {
    const bool toLine = mode == AppLayoutMode::DynamicLine;
    if (m_layoutMode == mode) {
        if (!animate) {
            m_layoutMorph.setImmediate(toLine ? 1.f : 0.f);
            m_layoutMorphing = false;
        }
        return;
    }
    int cur = focusedGlobalIndex();
    const int perPage = std::max(1, iconsPerPage());
    m_layoutMorphPage = (mode == AppLayoutMode::DynamicLine)
        ? m_page
        : (cur >= 0 ? cur / perPage : m_page);
    m_layoutMode = mode;
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        m_lineScrollOffset.setImmediate(cur >= 0 ? static_cast<float>(cur) : 0.f);
        layoutLine();
    } else {
        setPage(cur >= 0 ? cur / std::max(1, iconsPerPage()) : m_page);
        layoutPage();
    }
    if (cur >= 0 && cur < (int)m_allIcons.size() && m_allIcons[cur]->isFocusable()) {
        m_focus.setFocus(m_allIcons[cur].get());
    }

    if (!animate) {
        m_layoutMorph.setImmediate(toLine ? 1.f : 0.f);
        m_layoutMorphing = false;
        return;
    }

    m_layoutMorphing = true;
    m_layoutMorph.setImmediate(toLine ? 0.f : 1.f);
    m_layoutMorph.set(toLine ? 1.f : 0.f, kLayoutMorphDuration,
                      nxui::Easing::inOutCubic);
}

void IconGrid::rebindLayoutMorphAnchor() {
    if (!m_layoutMorphing)
        return;
    const int cur = focusedGlobalIndex();
    const int perPage = std::max(1, iconsPerPage());
    m_layoutMorphPage = cur >= 0 ? cur / perPage : m_page;
    if (cur >= 0)
        m_lineScrollOffset.setImmediate(static_cast<float>(cur));
    if (m_layoutMode == AppLayoutMode::Grid && cur >= 0) {
        const int wanted = cur / perPage;
        if (wanted != m_page)
            setPage(wanted);
    }
}

bool IconGrid::isDynamicLineScrolling() const {
    return m_layoutMode == AppLayoutMode::DynamicLine
        && (m_lineDragActive
            || std::abs(m_lineScrollOffset.value() - m_lineScrollOffset.target()) > 0.01f);
}

float IconGrid::lineItemSpacing() const {
    // Drag/flick: blend focus + side steps so stick travel matches the shelf.
    const RowTile tile = rowTile(m_rowShape);
    return tile.stepFocus * 0.45f + tile.stepSide * 0.55f;
}

float IconGrid::lineShelfCenterY() const {
    return m_rect.y + m_rect.height * (m_lineVerticallyCentered ? 0.50f : 0.66f);
}

float IconGrid::lineFocusedTileHeight() const {
    const RowTile tile = rowTile(m_rowShape);
    return tile.height * tile.scaleFocus;
}

float IconGrid::lineCarouselOffsetX(float d) const {
    // One open step out of focus, then even shelf pitch (tiles and posters).
    const RowTile tile = rowTile(m_rowShape);
    const float sign = d >= 0.f ? 1.f : -1.f;
    float rem = std::abs(d);
    float x = 0.f;
    const float take0 = std::min(rem, 1.f);
    x += take0 * tile.stepFocus;
    rem -= take0;
    if (rem > 0.f)
        x += rem * tile.stepSide;
    return sign * x;
}

void IconGrid::setLoops(bool loops) {
    if (m_loops == loops) return;
    m_loops = loops;
    if (m_layoutMode != AppLayoutMode::DynamicLine || m_allIcons.empty()) return;
    m_lineScrollOffset.setImmediate(static_cast<float>(std::max(0, focusedGlobalIndex())));
    m_lineLayoutCacheCount = -1;
    layoutLine();
}

bool IconGrid::rowCloses() const {
    return m_loops && static_cast<int>(m_allIcons.size()) >= switchu::loop::kMinRow;
}

float IconGrid::rowOffsetTo(int index) const {
    const float d = static_cast<float>(index) - m_lineScrollOffset.value();
    return rowCloses() ? switchu::loop::shortest(d, static_cast<int>(m_allIcons.size())) : d;
}

int IconGrid::rowIndex(int index) const {
    const int count = static_cast<int>(m_allIcons.size());
    if (rowCloses()) return switchu::loop::wrap(index, count);
    return index >= 0 && index < count ? index : -1;
}

int IconGrid::rowDistance(int a, int b) const {
    return switchu::loop::apart(a, b, static_cast<int>(m_allIcons.size()),
                                rowCloses() && m_layoutMode == AppLayoutMode::DynamicLine);
}

void IconGrid::beginLineDrag() {
    if (m_layoutMode != AppLayoutMode::DynamicLine || m_layoutMorphing)
        return;
    m_lineDragActive = true;
    m_lineDragStartOffset = m_lineScrollOffset.value();
    m_lineScrollOffset.setImmediate(m_lineDragStartOffset);
}

void IconGrid::dragLineToTouchDelta(float touchDeltaX) {
    if (!m_lineDragActive || m_layoutMode != AppLayoutMode::DynamicLine)
        return;
    const float spacing = std::max(1.f, lineItemSpacing());
    // Finger right → earlier titles (offset decreases); left → later titles.
    const float maxIdx = std::max(0.f, static_cast<float>(m_allIcons.size()) - 1.f);
    const float wanted = m_lineDragStartOffset - touchDeltaX / spacing;
    const float offset = rowCloses() ? wanted : std::clamp(wanted, 0.f, maxIdx);
    m_lineScrollOffset.setImmediate(offset);
    m_lineLayoutCacheCount = -1;
}

int IconGrid::nearestFocusableToLineOffset() const {
    if (m_allIcons.empty())
        return -1;
    const int prefer = static_cast<int>(std::lround(m_lineScrollOffset.value()));
    for (int dist = 0; dist < static_cast<int>(m_allIcons.size()); ++dist)
        for (const int side : {prefer + dist, prefer - dist})
            if (const int index = rowIndex(side); index >= 0
                && m_allIcons[static_cast<std::size_t>(index)]
                && m_allIcons[static_cast<std::size_t>(index)]->isFocusable())
                return index;
    return -1;
}

int IconGrid::endLineDrag() {
    if (!m_lineDragActive)
        return focusedGlobalIndex();
    m_lineDragActive = false;
    const int nearest = nearestFocusableToLineOffset();
    if (nearest < 0)
        return -1;
    // Short settle so release doesn't feel like a hard stop.
    constexpr float kDragSettleDuration = 0.22f;
    if (!focusGlobalIndex(nearest, false, kDragSettleDuration))
        return -1;
    return nearest;
}

void IconGrid::setDynamicLineUpTarget(nxui::Widget* target) {
    m_lineUpTarget = target;
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        for (auto& icon : m_allIcons) {
            if (icon)
                icon->setCustomNavigation(nxui::FocusDirection::UP, m_lineUpTarget);
        }
        return;
    }
    // Grid: top-row UP falls back to the chrome hub (Change View) via layoutPage.
    if (m_layoutMode == AppLayoutMode::Grid && !m_allIcons.empty())
        layoutPage();
}

void IconGrid::setDynamicLineDownTarget(nxui::Widget* target) {
    m_lineDownTarget = target;
    if (m_layoutMode != AppLayoutMode::DynamicLine)
        return;
    for (auto& icon : m_allIcons) {
        if (icon)
            icon->setCustomNavigation(nxui::FocusDirection::DOWN, m_lineDownTarget);
    }
}

void IconGrid::reconfigureLayout(int cols, int rows,
                                 float cellW, float cellH,
                                 float padX, float padY)
{
    m_cols  = cols;  m_rows = rows;
    m_cellW = cellW; m_cellH = cellH;
    m_padX  = padX;  m_padY  = padY;

    int perPage = iconsPerPage();
    m_totalPages = std::max(1, ((int)m_allIcons.size() + perPage - 1) / perPage);

    float gridW = m_cols * m_cellW + (m_cols - 1) * m_padX;
    float gridH = m_rows * m_cellH + (m_rows - 1) * m_padY;
    m_originX = (m_rect.width  - gridW) * 0.5f + m_rect.x;
    m_originY = (m_rect.height - gridH) * 0.5f + m_rect.y;

    if (m_layoutMode == AppLayoutMode::DynamicLine)
        layoutLine();
    else
        setPage(m_page);
}

nxui::Rect IconGrid::contentRect() const {
    if (m_layoutMode == AppLayoutMode::DynamicLine)
        return m_rect.shrunk(40.f);
    const float gridW = m_cols * m_cellW + (m_cols - 1) * m_padX;
    const float gridH = m_rows * m_cellH + (m_rows - 1) * m_padY;
    return {m_originX, m_originY, gridW, gridH};
}

void IconGrid::setPage(int page) {
    m_page = std::clamp(page, 0, m_totalPages - 1);
    layoutPage();
}

void IconGrid::layoutPage() {
    nxui::Widget* prevFocused = m_focus.current();

    clearChildren();
    int start = m_page * iconsPerPage();
    int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());

    std::vector<nxui::Widget*> fItems;

    for (int i = start; i < end; ++i) {
        auto& icon = m_allIcons[i];
        icon->setCustomNavigation(nxui::FocusDirection::LEFT, nullptr);
        icon->setCustomNavigation(nxui::FocusDirection::RIGHT, nullptr);
        icon->setCustomNavigation(nxui::FocusDirection::UP, nullptr);
        icon->setCustomNavigation(nxui::FocusDirection::DOWN, m_lineDownTarget);
        icon->setRect(gridSlotRect(i));
        addChild(icon);
        if (icon->isFocusable())
            fItems.push_back(icon.get());
    }

    bindGridNavigation(start, end);
    bindEdgeActions(start, end);

    m_focus.setGrid(fItems, m_cols);
    if (prevFocused) {
        for (auto* item : fItems) {
            if (item == prevFocused) {
                m_focus.setFocus(prevFocused);
                break;
            }
        }
    }
}

void IconGrid::bindGridNavigation(int start, int end) {
    std::vector<GridNavigationItem> items;
    items.reserve(static_cast<std::size_t>(std::max(0, end - start)));
    for (int index = start; index < end; ++index) {
        const auto& icon = m_allIcons[static_cast<std::size_t>(index)];
        if (!icon || !icon->isFocusable() || !icon->isVisible()) continue;
        const int local = index - start;
        items.push_back({index, local % m_cols, local / m_cols,
                         std::max(1, icon->gridSpanColumns()),
                         std::max(1, icon->gridSpanRows())});
    }

    const auto nearestSideTarget = [](const GlossyIcon& source,
                                      const std::vector<nxui::Widget*>& targets) {
        nxui::Widget* best = nullptr;
        float bestDistance = std::numeric_limits<float>::max();
        const float sourceY = source.focusRect().y + source.focusRect().height * 0.5f;
        for (auto* target : targets) {
            if (!target || !target->isVisible() || !target->isFocusable()) continue;
            const auto rect = target->focusRect();
            const float distance = std::abs(rect.y + rect.height * 0.5f - sourceY);
            if (distance < bestDistance) {
                best = target;
                bestDistance = distance;
            }
        }
        return best;
    };
    const auto bind = [&](GlossyIcon& source, const GridNavigationItem& item,
                          nxui::FocusDirection focusDirection,
                          GridNavigationDirection gridDirection) {
        const int target = findGridNavigationTarget(items, item.index, gridDirection);
        nxui::Widget* destination = target >= 0
            ? m_allIcons[static_cast<std::size_t>(target)].get() : nullptr;
        if (!destination && gridDirection == GridNavigationDirection::Left &&
            item.column == 0)
            destination = nearestSideTarget(source, m_gridLeftTargets);
        if (!destination && gridDirection == GridNavigationDirection::Right &&
            item.column + std::max(1, item.columns) >= m_cols)
            destination = nearestSideTarget(source, m_gridRightTargets);
        // Top of the page: land on Change View (chrome hub) instead of drifting
        // to the user tile via spatial search.
        if (!destination && gridDirection == GridNavigationDirection::Up)
            destination = m_lineUpTarget;
        source.setCustomNavigation(focusDirection,
                                   destination);
    };
    for (const auto& item : items) {
        auto& source = *m_allIcons[static_cast<std::size_t>(item.index)];
        bind(source, item, nxui::FocusDirection::LEFT,
             GridNavigationDirection::Left);
        bind(source, item, nxui::FocusDirection::RIGHT,
             GridNavigationDirection::Right);
        bind(source, item, nxui::FocusDirection::UP,
             GridNavigationDirection::Up);
        bind(source, item, nxui::FocusDirection::DOWN,
             GridNavigationDirection::Down);
    }
}

void IconGrid::setGridSideTargets(std::vector<nxui::Widget*> left,
                                  std::vector<nxui::Widget*> right) {
    m_gridLeftTargets = std::move(left);
    m_gridRightTargets = std::move(right);
    if (m_layoutMode == AppLayoutMode::Grid)
        layoutPage();
}

int IconGrid::spanAnchorAt(nxui::Vec2 center, int columns, int rows) const {
    const float pitchX = m_cellW + m_padX, pitchY = m_cellH + m_padY;
    const auto cell = [](float middle, float origin, float pitch, int span, int count) {
        const float start = (middle - origin) / pitch - span * 0.5f;
        return std::clamp(static_cast<int>(std::lround(start)), 0, std::max(0, count - span));
    };
    return m_page * iconsPerPage()
        + cell(center.y, m_originY, pitchY, std::max(1, rows), m_rows) * m_cols
        + cell(center.x, m_originX, pitchX, std::max(1, columns), m_cols);
}

nxui::Rect IconGrid::cellsRect(int globalIndex, int columns, int rows, const GlossyIcon* icon) const {
    const int local = globalIndex % std::max(1, iconsPerPage());
    const int column = local % std::max(1, m_cols);
    const int row = local / std::max(1, m_cols);
    const int spanColumns = std::max(1, columns);
    const int spanRows = std::max(1, rows);
    const nxui::Rect cells{m_originX + column * (m_cellW + m_padX),
                           m_originY + row * (m_cellH + m_padY),
                           m_cellW * spanColumns + m_padX * (spanColumns - 1),
                           m_cellH * spanRows + m_padY * (spanRows - 1)};
    if (!onShelves()) return cells;
    // A cartridge keeps its own shape and the rest that of the plain grid, all
    // of them standing on the shelf.
    const bool shell = icon && !icon->isGifted() && icon->entryKind() == GridEntryKind::Application;
    const float plainPad = m_padX * 0.8f;
    const float aspect = shell ? folderShellAspect(icon->ownShell())
        : (m_cellW * spanRows + plainPad * (spanRows - 1)) / cells.width;
    const float width = std::min(cells.width, cells.height / aspect);
    return {cells.center().x - width * 0.5f, cells.bottom() - width * aspect, width, width * aspect};
}

void IconGrid::setCardCase(bool inCase, RowShape shell) {
    const bool before = onShelves();
    m_inCase = inCase;
    m_gridShell = shell;
    if (!onShelves()) return;
    if (!before) m_shelvesIn.setImmediate(0.f);
    if (m_shelvesIn.target() != 1.f) m_shelvesIn.set(1.f, 0.30f, nxui::Easing::outCubic);
}

nxui::Rect IconGrid::gridSpanRect(int globalIndex, int columns, int rows, const GlossyIcon* icon) const {
    if (globalIndex < 0 || globalIndex >= static_cast<int>(m_allIcons.size()))
        return {};
    const nxui::Rect slot = cellsRect(globalIndex, columns, rows, icon);
    // The single-row carousel has its own fixed metrics and animation. Edit
    // ghosts/cursors must follow that displayed rect instead of reconstructing
    // a cell from the configurable grid dimensions.
    // still travelling
    if (m_layoutMorphing)
        return morphBlend(globalIndex, slot);
    if (m_layoutMode == AppLayoutMode::DynamicLine)
        return dynamicIconRect(globalIndex);
    return slot;
}

nxui::Rect IconGrid::gridSpanRect(int globalIndex, const GlossyIcon& icon) const {
    return gridSpanRect(globalIndex, icon.gridSpanColumns(), icon.gridSpanRows(), &icon);
}

void IconGrid::layoutLine() {
    nxui::Widget* prevFocused = m_focus.current();
    clearChildren();

    // Grid folder edge-paging registers DLeft/DRight actions on column edges.
    // In-place Grid→line morph reuses those icons; if the actions stick around
    // they fire before custom nav and dead-end RIGHT on the old last column
    // (e.g. title 5 in a 5×N folder).
    auto clearEdgePagingActions = [](nxui::Widget& w) {
        w.removeAction(static_cast<uint64_t>(nxui::Button::DLeft));
        w.removeAction(static_cast<uint64_t>(nxui::Button::DRight));
        w.removeAction(static_cast<uint64_t>(nxui::Button::LStickL));
        w.removeAction(static_cast<uint64_t>(nxui::Button::LStickR));
        w.removeAction(static_cast<uint64_t>(nxui::Button::RStickL));
        w.removeAction(static_cast<uint64_t>(nxui::Button::RStickR));
    };

    int first = -1, last = -1;
    for (int i = 0; m_loops && i < (int)m_allIcons.size(); ++i) {
        if (!m_allIcons[(size_t)i] || !m_allIcons[(size_t)i]->isFocusable()) continue;
        if (first < 0) first = i;
        last = i;
    }

    std::vector<nxui::Widget*> fItems;
    fItems.reserve(m_allIcons.size());
    for (size_t i = 0; i < m_allIcons.size(); ++i) {
        auto& icon = m_allIcons[i];
        clearEdgePagingActions(*icon);
        int left = -1;
        for (int j = (int)i - 1; j >= 0; --j) {
            if (m_allIcons[(size_t)j] && m_allIcons[(size_t)j]->isFocusable()) {
                left = j;
                break;
            }
        }
        int right = -1;
        for (int j = (int)i + 1; j < (int)m_allIcons.size(); ++j) {
            if (m_allIcons[(size_t)j] && m_allIcons[(size_t)j]->isFocusable()) {
                right = j;
                break;
            }
        }
        if (left < 0) left = last; // endless
        if (right < 0) right = first;
        // Dead-end at the strip ends (self). nullptr would fall through to
        // spatial nav and yank focus into the left/right sidebar chrome.
        icon->setCustomNavigation(nxui::FocusDirection::LEFT,
                                  left >= 0 ? m_allIcons[(size_t)left].get()
                                            : icon.get());
        icon->setCustomNavigation(nxui::FocusDirection::RIGHT,
                                  right >= 0 ? m_allIcons[(size_t)right].get()
                                             : icon.get());
        icon->setCustomNavigation(nxui::FocusDirection::UP, m_lineUpTarget);
        icon->setCustomNavigation(nxui::FocusDirection::DOWN, nullptr);
        addChild(icon);
        if (icon->isFocusable())
            fItems.push_back(icon.get());
    }

    m_focus.setGrid(fItems, std::max(1, (int)fItems.size()));

    if (prevFocused) {
        for (auto* item : fItems) {
            if (item == prevFocused) {
                m_focus.setFocus(prevFocused);
                break;
            }
        }
    }
}

void IconGrid::bindEdgeActions(int start, int end) {
    if (!m_edgePaging || m_cols <= 0)
        return;
    for (int i = start; i < end; ++i) {
        nxui::Widget* w = m_allIcons[i].get();
        const int col = (i - start) % m_cols;
        if (col == m_cols - 1) {
            auto next = [this]() { if (m_onEdgePage) m_onEdgePage(+1); };
            w->addAction(static_cast<uint64_t>(nxui::Button::DRight), next);
            w->addAction(static_cast<uint64_t>(nxui::Button::LStickR), next);
            w->addAction(static_cast<uint64_t>(nxui::Button::RStickR), next);
        }
        if (col == 0) {
            auto prev = [this]() { if (m_onEdgePage) m_onEdgePage(-1); };
            w->addAction(static_cast<uint64_t>(nxui::Button::DLeft), prev);
            w->addAction(static_cast<uint64_t>(nxui::Button::LStickL), prev);
            w->addAction(static_cast<uint64_t>(nxui::Button::RStickL), prev);
        }
    }
}

void IconGrid::positionPage(int page, float dx) {
    const int start = page * iconsPerPage();
    const int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    for (int i = start; i < end; ++i) {
        nxui::Rect slot = gridSlotRect(i);
        slot.x += dx;
        m_allIcons[i]->setRect(slot);
    }
}

float IconGrid::pageStride() const {
    const float gridW = m_cols * m_cellW + (m_cols - 1) * m_padX;
    return std::max(m_rect.width, (m_originX - m_rect.x) + gridW + m_padX);
}

int IconGrid::focusedGlobalIndex() const {
    auto* cur = m_focus.current();
    if (!cur)
        return -1;
    for (int i = 0; i < (int)m_allIcons.size(); ++i) {
        if (m_allIcons[i].get() == cur)
            return i;
    }
    return -1;
}

bool IconGrid::isCartridge(const GlossyIcon& icon) const {
    return isShell(m_rowShape) && (icon.isCardCase()
        || (icon.entryKind() == GridEntryKind::Application && !icon.isGifted()));
}

bool IconGrid::isSolid(const GlossyIcon& icon) const {
    return isCartridge(icon) || icon.isFolder3d() || (icon.isWidget() && (isShell(m_rowShape) || icon.standsAlone()));
}

float IconGrid::rowAmount() const {
    if (m_layoutMorphing) return clamp01(m_layoutMorph.value());
    return m_layoutMode == AppLayoutMode::DynamicLine ? 1.f : 0.f;
}

IconGrid::ShellNow IconGrid::shellNow(const GlossyIcon& icon) const {
    const float row = rowAmount();
    const bool onRow = isCartridge(icon);
    const bool onGrid = isShell(m_gridShell) && !icon.isGifted()
        && icon.entryKind() == GridEntryKind::Application;
    const auto colorOf = [&](RowShape shape) { return m_shellColors[static_cast<std::size_t>(shape)]; };
    ShellNow mine{m_rowShape, onRow ? row : 0.f, colorOf(m_rowShape)};
    if (m_rowShape == RowShape::Mixed) { // each game in its own
        mine.shape = icon.isCardCase() ? RowShape::Cartridge : icon.ownShell();
        if (icon.ownShellColor() != kShellSameColor) mine.color = icon.ownShellColor();
    }
    if (!onGrid) return mine;
    ShellNow inCase{m_gridShell, 1.f, colorOf(m_gridShell)};
    if (m_gridShell == RowShape::Mixed) { // each game in its own
        inCase.shape = icon.ownShell();
        if (icon.ownShellColor() != kShellSameColor) inCase.color = icon.ownShellColor();
    }
    if (onRow && mine.shape == inCase.shape && mine.color == inCase.color) return inCase;
    // From one to the other it is a bare tile for a moment.
    if (row < 0.5f) return {inCase.shape, 1.f - row * 2.f, inCase.color};
    mine.amount = onRow ? row * 2.f - 1.f : 0.f;
    return mine;
}

void IconGrid::dress(GlossyIcon& icon, float turn) const {
    const ShellNow now = shellNow(icon);
    icon.setCartridge(now.amount, turn, now.shape, now.color);
}

IconGrid::Worn IconGrid::wornBy(GlossyIcon& icon) const {
    dress(icon);
    const Worn worn{shellOf(icon), icon.shellColorNow(), icon.lean().x};
    icon.setCartridge(0.f);
    return worn;
}

RowTile IconGrid::rowTileOf(const GlossyIcon& icon) const {
    if (icon.isSquareCase()) return rowTile(isShell(m_rowShape) ? RowShape::Disc : RowShape::Square);
    const bool shell = isCartridge(icon);
    if (shell && m_rowShape == RowShape::Mixed)
        return mixedTile(icon.isCardCase() ? RowShape::Cartridge : icon.ownShell());
    const bool poster = isPosterRow(m_rowShape) && icon.usesPosterFrame();
    return rowTile(shell || poster || m_rowShape == RowShape::Wide ? m_rowShape : RowShape::Square);
}

// The ones at the sides look at the middle; the focused one, at the player.
float IconGrid::cartridgeTurn(int index) const {
    if (!isSolid(*m_allIcons[(std::size_t)index])) return 0.f;
    const float row = rowAmount();
    const float d = rowOffsetTo(index);
    return -std::clamp(d, -1.f, 1.f) * kCartridgeTurn * row;
}

void IconGrid::leanFocused(const nxui::Vec2& angles, bool swings) {
    const nxui::Widget* focused = m_focus.current();
    for (auto& icon : m_allIcons) {
        const bool leans = icon.get() == focused && !icon->isGifted()
            && (icon->entryKind() == GridEntryKind::Application || icon->isSolidFolder() || icon->isWidget());
        icon->leanTo(leans ? angles : nxui::Vec2{}, leans && swings);
    }
}

// As it is drawn: in its shell, that it only has meanwhile.
nxui::Silhouette IconGrid::contourOf(GlossyIcon& tile, const nxui::Rect& body, float radius) const {
    float turn = 0.f;
    for (int i = 0; i < (int)m_allIcons.size(); ++i)
        if (m_allIcons[(std::size_t)i].get() == &tile) turn = cartridgeTurn(i);
    dress(tile, turn);
    const nxui::Silhouette contour = tile.contour(body, radius);
    tile.setCartridge(0.f);
    return contour;
}

nxui::Rect IconGrid::dynamicIconRect(int index, float* outScale,
                                     float* outOpacity,
                                     float* outDistance) const {
    const float centerX = m_rect.x + m_rect.width * 0.5f;
    // Logos on: sit in the lower half so the logo band stays clear. Logos off:
    // true mid-band so tiles/posters feel centered (HOME + folders).
    const float lineCenterY = lineShelfCenterY();
    // Carousel sizing is independent of grid density. Square icons stay square;
    // apps with a Poster and folders (when posters are enabled) use tall 2:3.
    const GlossyIcon* icon = index >= 0 && index < (int)m_allIcons.size()
        ? m_allIcons[(std::size_t)index].get() : nullptr;
    const bool poster = icon && isPosterRow(m_rowShape) && icon->usesPosterFrame();
    const bool cartridge = icon && isCartridge(*icon);
    const RowTile tile = icon ? rowTileOf(*icon)
        : rowTile(m_rowShape == RowShape::Wide ? m_rowShape : RowShape::Square);

    const float d = rowOffsetTo(index);
    const float absD = std::abs(d);
    float s = 1.f;
    float a = 1.f;
    // Posters: Home NX–style near sides + modest hero.
    // Tiles: flatter scale so neighbours stay large and fill the shelf.
    const float sNear = tile.scaleNear;
    const float sFar  = tile.scaleFar;
    const float sFocus = tile.scaleFocus;
    float focusBlend = 0.f;
    if (absD <= 1.0f) {
        // Only the focused (and transitioning) tile grows into near-side size.
        const float centerBlend = 1.f - absD;
        focusBlend = centerBlend * centerBlend * (3.f - 2.f * centerBlend);
        s = sNear + focusBlend * (sFocus - sNear);
        a = 0.88f + focusBlend * 0.12f;
    } else if (poster && m_rowShape == RowShape::Tall) {
        // ±1 stay full near size; ±2 taper slightly toward the edge.
        if (absD <= 2.0f) {
            const float t = std::clamp(absD - 1.0f, 0.f, 1.f);
            s = sNear + (sFar - sNear) * t;
            a = 0.88f;
        } else {
            s = sFar;
            a = std::max(0.0f, 0.88f - (absD - 2.0f) * 1.6f);
        }
    } else {
        if (absD <= 2.0f) {
            const float t = std::clamp(absD - 1.0f, 0.f, 1.f);
            s = sNear + (sFar - sNear) * t;
            a = 0.90f;
        } else {
            s = std::max(0.72f, sFar - (absD - 2.0f) * 0.08f);
            a = std::max(0.0f, 0.84f - (absD - 2.0f) * 0.22f);
        }
    }

    if (icon && isSolid(*icon)) // only the last ones, at the edge, fade
        a = std::min(1.f, a / 0.62f);

    const float w = tile.width * s;
    const float h = tile.height * s;
    float centerY = lineCenterY;
    // Landscape: focused posters and cartridges rise toward screen mid, and a widget
    // among them. Portrait: keep the same baseline as neighbours so the carousel stays level.
    const bool portraitLine = m_rect.height > m_rect.width + 0.5f;
    const bool rises = poster || cartridge || m_lineAllRise
        || (icon && (icon->isWidget() || icon->isFolder3d()) && (isShell(m_rowShape) || isPosterRow(m_rowShape)));
    if (rises && focusBlend > 0.f && !portraitLine) {
        // Clear the clock capsule (~y 70) and leave room for the title pill.
        constexpr float kTopPad = 100.f;
        constexpr float kBottomPad = 128.f;
        const float layoutH = m_rect.height > 1.f ? (m_rect.y * 2.f + m_rect.height) : 720.f;
        const float screenH = std::max(m_rect.bottom(), layoutH);
        const float focusedCenterY = kTopPad + (screenH - kTopPad - kBottomPad) * 0.5f;
        centerY = lineCenterY + (focusedCenterY - lineCenterY) * focusBlend;
    }
    const float x = centerX + lineCarouselOffsetX(d) - w * 0.5f;
    const float y = centerY - h * 0.5f;

    if (outScale) *outScale = s;
    if (outOpacity) *outOpacity = a;
    if (outDistance) *outDistance = absD;
    return {x, y, w, h};
}

nxui::Rect IconGrid::gridSlotRect(int globalIndex) const {
    if (globalIndex < 0 || globalIndex >= (int)m_allIcons.size())
        return {};
    const GlossyIcon* icon = m_allIcons[(std::size_t)globalIndex].get();
    return icon ? cellsRect(globalIndex, icon->gridSpanColumns(), icon->gridSpanRows(), icon)
                : cellsRect(globalIndex, 1, 1, nullptr);
}

nxui::Rect IconGrid::morphBlend(int globalIndex, const nxui::Rect& gridRect) const {
    const int perPage = std::max(1, iconsPerPage());
    const int start = m_layoutMorphPage * perPage;
    const nxui::Rect line = dynamicIconRect(globalIndex);
    const bool inGrid = globalIndex >= start && globalIndex < start + perPage;
    return nxui::Rect::lerp(inGrid ? gridRect : line, line,
                            clamp01(m_layoutMorph.value()));
}

nxui::Rect IconGrid::focusedDisplayRect() const {
    const int focused = focusedGlobalIndex();
    if (m_layoutMorphing && focused >= 0)
        return morphBlend(focused, gridSlotRect(focused));
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        if (focused >= 0)
            return dynamicIconRect(focused);
    }
    if (auto* cur = m_focus.current())
        return cur->focusRect();
    return {};
}

bool IconGrid::focusGlobalIndex(int idx, bool instant, float durationSec, int dir) {
    if (idx < 0 || idx >= (int)m_allIcons.size())
        return false;
    if (!m_allIcons[idx] || !m_allIcons[idx]->isFocusable())
        return false;

    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        m_focus.setFocus(m_allIcons[idx].get());
        // Opening or closing a folder rebuilds the model while the carousel
        // still holds the offset of the other tree; animating from there would
        // visibly scroll through the whole row, so snap instead.
        if (instant)
            m_lineScrollOffset.setImmediate(static_cast<float>(idx));
        else {
            const float dur = durationSec > 0.f ? durationSec : kLineScrollDuration;
            m_lineScrollOffset.set(rowCloses()
                ? switchu::loop::place(idx, m_lineScrollOffset.value(), (int)m_allIcons.size(), dir)
                : static_cast<float>(idx), dur, nxui::Easing::outCubic);
        }
        return true;
    }

    int perPage = iconsPerPage();
    if (perPage <= 0)
        return false;

    int wantedPage = idx / perPage;
    if (wantedPage != m_page)
        setPage(wantedPage);

    m_focus.setFocus(m_allIcons[idx].get());
    return true;
}

bool IconGrid::swapSlots(int a, int b) {
    if (a < 0 || b < 0 || a >= (int)m_allIcons.size() || b >= (int)m_allIcons.size())
        return false;
    if (a == b)
        return true;

    std::swap(m_allIcons[a], m_allIcons[b]);
    if (m_layoutMode == AppLayoutMode::DynamicLine)
        layoutLine();
    else
        layoutPage();
    return true;
}

bool IconGrid::swapPages(int a, int b) {
    const int perPage = iconsPerPage();
    if (m_layoutMode != AppLayoutMode::Grid || a < 0 || b < 0 || a == b || perPage <= 0 ||
        (std::max(a, b) + 1) * perPage > static_cast<int>(m_allIcons.size()))
        return false;
    std::swap_ranges(m_allIcons.begin() + a * perPage, m_allIcons.begin() + (a + 1) * perPage,
                     m_allIcons.begin() + b * perPage);
    layoutPage();
    return true;
}

void IconGrid::nudgePage(int dir) {
    if (m_layoutMode != AppLayoutMode::Grid || dir == 0 || m_sliding)
        return;
    // Unlike bumpEdge(), again at once on every press (a held arrow repeats).
    m_bumping = true;
    m_edgeBump.set(dir * kEdgeBumpDistance * 1.6f, 0.08f, nxui::Easing::outCubic);
    m_edgeBump.onComplete([this]() {
        m_edgeBump.set(0.f, 0.30f, nxui::Easing::outBack);
    });
}

std::vector<GlossyIcon*> IconGrid::pageIcons() const {
    std::vector<GlossyIcon*> out;
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        int cur = focusedGlobalIndex();
        int center = cur >= 0 ? cur : 0;
        int start = std::max(0, center - 4);
        int end = std::min((int)m_allIcons.size(), center + 5);
        for (int i = start; i < end; ++i)
            out.push_back(m_allIcons[i].get());
        return out;
    }
    int start = m_page * iconsPerPage();
    int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    for (int i = start; i < end; ++i) out.push_back(m_allIcons[i].get());
    return out;
}

int IconGrid::hitTest(float screenX, float screenY) const {
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        for (int i = 0; i < (int)m_allIcons.size(); ++i) {
            nxui::Rect r = dynamicIconRect(i);
            if (r.contains(screenX, screenY))
                return i;
        }
        return -1;
    }
    int start = m_page * iconsPerPage();
    int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    for (int i = start; i < end; ++i) {
        if (!m_allIcons[i] || !m_allIcons[i]->isVisible())
            continue; // Skip WidgetContinuation placeholders under multi-cell folders.
        nxui::Rect r = m_allIcons[i]->focusRect();
        if (r.contains(screenX, screenY))
            return i - start;
    }
    return -1;
}

void IconGrid::startAppearAnimation(const IconAppearOptions& opt) {
    if (opt.fromTile) { // the shelves of a folder, once it is open
        m_shelvesIn.setImmediate(0.f);
        m_shelvesIn.set(1.f, 0.30f, nxui::Easing::outCubic, opt.baseDelay);
    }
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        int cur = focusedGlobalIndex();
        int center = cur >= 0 ? cur : 0;
        for (int i = 0; i < (int)m_allIcons.size(); ++i) {
            float dist = static_cast<float>(std::abs(i - center));
            float delay = std::min(0.40f, dist * 0.06f);
            if (opt.fromTile)
                m_allIcons[i]->setAppearOrigin(opt.origin);
            m_allIcons[i]->startAppear(opt.baseDelay + delay);
        }
        return;
    }
    int start = m_page * iconsPerPage();
    int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    int maxDist = (m_cols - 1) + (m_rows - 1);
    // Only this page comes in; a new icon is see-through until it has.
    for (int i = 0; i < (int)m_allIcons.size(); ++i)
        if (i < start || i >= end) m_allIcons[i]->forceVisible();
    for (int i = start; i < end; ++i) {
        int local = i - start;
        int col   = local % m_cols;
        int row   = local / m_cols;
        float t   = maxDist > 0 ? (float)(col + row) / maxDist : 0.f;
        if (opt.fromTile)
            m_allIcons[i]->setAppearOrigin(opt.origin);
        m_allIcons[i]->startAppear(opt.baseDelay + t * opt.stagger);
    }
}

void IconGrid::animateDisplacedTile(int displacedPrevious, int displacedCurrent) {
    if (m_layoutMode != AppLayoutMode::Grid || m_sliding || m_bumping)
        return;

    const int count = static_cast<int>(m_allIcons.size());
    const int perPage = std::max(1, iconsPerPage());
    const int page = m_page;
    if (displacedCurrent < 0 || displacedCurrent >= count ||
        displacedCurrent / perPage != page)
        return;
    GlossyIcon* icon = m_allIcons[static_cast<std::size_t>(displacedCurrent)].get();
    if (!icon)
        return;

    const int spanColumns = std::max(1, icon->gridSpanColumns());
    const int spanRows = std::max(1, icon->gridSpanRows());
    if (displacedPrevious >= 0 && displacedPrevious < count &&
        displacedPrevious / perPage == page) {
        icon->startGlideFrom(
            gridSpanRect(displacedPrevious, spanColumns, spanRows, icon),
            kSwapGlideDuration);
        return;
    }
    // Came from another page: enter from the side that page sits on, the same
    // direction a page slide would have travelled.
    nxui::Rect from = gridSpanRect(displacedCurrent, spanColumns, spanRows, icon);
    const bool fromEarlierPage =
        displacedPrevious < 0 ||
        (displacedCurrent / perPage) > (displacedPrevious / perPage);
    from.x += (fromEarlierPage ? -1.f : 1.f) * pageStride();
    icon->setAppearOrigin(from);
    icon->startAppear(0.f);
}

void IconGrid::startDisappearAnimation(const IconAppearOptions& opt, float dur) {
    m_shelvesIn.set(0.f, dur, nxui::Easing::outCubic);
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        for (auto& icon : m_allIcons)
            icon->startDisappear(opt.origin, opt.baseDelay, dur);
        return;
    }
    int start = m_page * iconsPerPage();
    int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    int maxDist = (m_cols - 1) + (m_rows - 1);
    for (int i = start; i < end; ++i) {
        int local = i - start;
        int col   = local % m_cols;
        int row   = local / m_cols;
        float t   = maxDist > 0 ? (float)(col + row) / maxDist : 0.f;
        m_allIcons[i]->startDisappear(opt.origin, opt.baseDelay + (1.f - t) * opt.stagger, dur);
    }
}

void IconGrid::startCascadeAnimation() {
    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        startAppearAnimation();
        return;
    }
    constexpr float kRowsStagger = 0.30f;
    constexpr float kColumnsStagger = 0.10f;
    const int start = m_page * iconsPerPage();
    const int end = std::min(start + iconsPerPage(), (int)m_allIcons.size());

    // Measured on the tiles' own rects so a 2x2 counts as what it covers.
    float top = 720.f, bottom = 0.f, left = 1280.f, right = 0.f;
    for (int i = start; i < end; ++i) {
        const nxui::Rect& r = m_allIcons[i]->rect();
        top = std::min(top, r.bottom());
        bottom = std::max(bottom, r.bottom());
        left = std::min(left, r.x);
        right = std::max(right, r.x);
    }
    // Lowest first: otherwise later tiles would fall through the ones already landed.
    for (int i = start; i < end; ++i) {
        const nxui::Rect& r = m_allIcons[i]->rect();
        const float rowT = bottom > top ? (bottom - r.bottom()) / (bottom - top) : 0.f;
        const float columnT = right > left ? (r.x - left) / (right - left) : 0.f;
        nxui::Rect from = r;
        from.y = -r.height;
        m_allIcons[i]->setAppearOrigin(from);
        m_allIcons[i]->startAppear(rowT * kRowsStagger + columnT * kColumnsStagger);
    }
}

void IconGrid::startFadeAnimation() {
    constexpr float kStagger = 0.2f;
    constexpr float kFadeSeconds = 0.65f;
    const bool line = m_layoutMode == AppLayoutMode::DynamicLine;
    const int start = line ? 0 : m_page * iconsPerPage();
    const int end = line ? static_cast<int>(m_allIcons.size())
                         : std::min(start + iconsPerPage(), (int)m_allIcons.size());
    const int maxDist = std::max(1, (m_cols - 1) + (m_rows - 1));
    for (int i = start; i < end; ++i) {
        const int local = i - start;
        const float t = line ? 0.f : (float)(local % m_cols + local / m_cols) / maxDist;
        // An origin on its own slot: full size, only the opacity moves.
        m_allIcons[i]->setAppearOrigin(m_allIcons[i]->rect());
        m_allIcons[i]->startAppear(t * kStagger, kFadeSeconds);
    }
}

void IconGrid::startPageTransition(int targetPage, int dir) {
    if (m_layoutMode == AppLayoutMode::DynamicLine) return;

    targetPage = std::clamp(targetPage, 0, m_totalPages - 1);
    if (targetPage == m_page) return;

    m_bumping = false;
    m_edgeBump.setImmediate(0.f);

    const int fromPage = m_page;
    const int oldGlobalFocus = focusedGlobalIndex();
    const int wantedLocalCell = oldGlobalFocus >= 0
        ? oldGlobalFocus % std::max(1, iconsPerPage()) : 0;
    setPage(targetPage);

    // Preserve the logical cell when paging. A continuation cell belonging to
    // a large widget is not focusable, so choose the closest real anchor
    // instead of accepting FocusManager's unrelated first-item fallback.
    const int pageStart = targetPage * iconsPerPage();
    const int pageEnd = std::min(pageStart + iconsPerPage(),
                                 static_cast<int>(m_allIcons.size()));
    int best = -1;
    int bestDistance = std::numeric_limits<int>::max();
    const int wantedColumn = wantedLocalCell % std::max(1, m_cols);
    const int wantedRow = wantedLocalCell / std::max(1, m_cols);
    const nxui::Vec2 wantedCenter{
        m_originX + wantedColumn * (m_cellW + m_padX) + m_cellW * 0.5f,
        m_originY + wantedRow * (m_cellH + m_padY) + m_cellH * 0.5f};
    for (int index = pageStart; index < pageEnd; ++index) {
        if (!m_allIcons[static_cast<std::size_t>(index)] ||
            !m_allIcons[static_cast<std::size_t>(index)]->isFocusable())
            continue;
        if (m_allIcons[static_cast<std::size_t>(index)]->focusRect().contains(
                wantedCenter.x, wantedCenter.y)) {
            best = index;
            break;
        }
        const int local = index - pageStart;
        const int distance = std::abs(local % std::max(1, m_cols) - wantedColumn) +
                             std::abs(local / std::max(1, m_cols) - wantedRow);
        if (distance < bestDistance) {
            best = index;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        m_focus.setFocus(m_allIcons[static_cast<std::size_t>(best)].get());

    if (m_pageTransition != 0) {
        m_sliding = false;
        if (m_pageTransition == 2) {
            startFadeAnimation();
        } else if (m_pageTransition == 4) {
            startCascadeAnimation();
        } else if (m_pageTransition == 3) {
            const int start = m_page * iconsPerPage();
            const int end = std::min(start + iconsPerPage(), (int)m_allIcons.size());
            for (int i = start; i < end; ++i)
                m_allIcons[i]->forceVisible();
        } else {
            startAppearAnimation();
        }
        if (m_onPageSwitched) m_onPageSwitched();
        return;
    }

    m_slidePrevPage = fromPage;
    m_slideDir = dir != 0 ? dir : (targetPage > fromPage) ? 1 : -1;
    m_slideT = 0.f;
    m_sliding = true;

    const int start = m_page * iconsPerPage();
    const int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    for (int i = start; i < end; ++i)
        m_allIcons[i]->forceVisible();
    // The outgoing page slides out at full opacity too: a first page change
    // while the startup cascade is still running used to show through it.
    const int prevStart = m_slidePrevPage * iconsPerPage();
    const int prevEnd = std::min(prevStart + iconsPerPage(), (int)m_allIcons.size());
    for (int i = prevStart; i < prevEnd; ++i)
        m_allIcons[i]->forceVisible();

    const float stride = pageStride();
    m_slideInDx  = stride * (float)m_slideDir;
    m_slideOutDx = 0.f;
    positionPage(m_page, m_slideInDx);

    if (m_onPageSwitched) m_onPageSwitched();
}

void IconGrid::bumpEdge(int dir) {
    if (m_layoutMode == AppLayoutMode::DynamicLine) return;
    if (dir == 0 || m_sliding || m_bumping)
        return;
    m_bumping = true;
    m_edgeBump.set(-dir * kEdgeBumpDistance, 0.10f, nxui::Easing::outCubic);
    m_edgeBump.onComplete([this]() {
        m_edgeBump.set(0.f, 0.34f, nxui::Easing::outElastic);
    });
}

void IconGrid::onUpdate(float dt) {
    if (m_layoutMorphing) {
        // AnimationManager advances the tween; this only clears the flag.
        if (std::abs(m_layoutMorph.value() - m_layoutMorph.target()) < 0.001f) {
            m_layoutMorph.setImmediate(m_layoutMorph.target());
            m_layoutMorphing = false;
        }
    }

    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        m_lineScrollOffset.update(dt);
        int cur = focusedGlobalIndex();
        // While the finger owns the offset, do not re-anchor to focus.
        if (!m_lineDragActive && cur >= 0) {
            const int count = (int)m_allIcons.size();
            const bool closes = rowCloses();
            const float target = m_lineScrollOffset.target();
            const float off = target - static_cast<float>(cur);
            if (std::abs(closes ? switchu::loop::shortest(off, count) : off) > 0.001f)
                m_lineScrollOffset.set(closes
                    ? switchu::loop::place(cur, m_lineScrollOffset.value(), count)
                    : static_cast<float>(cur), kLineScrollDuration, nxui::Easing::outCubic);
            else if (closes && std::abs(off) > 0.001f
                     && std::abs(m_lineScrollOffset.value() - target) < 0.0005f)
                m_lineScrollOffset.setImmediate(static_cast<float>(cur)); // a lap done: the same place
        }

        // Every rect on the line is a pure function of the scroll offset and
        // the grid rect. At rest both are constant, so recomputing them each
        // frame produced identical values for the whole installed library.
        // Recompute only when one of those inputs moved.
        const float offsetNow = m_lineScrollOffset.value();
        const bool layoutDirty =
            m_lineLayoutCacheCount != (int)m_allIcons.size()
            || std::abs(m_lineLayoutCacheOffset - offsetNow) > 0.0001f
            || std::abs(m_lineLayoutCacheRect.x - m_rect.x) > 0.0001f
            || std::abs(m_lineLayoutCacheRect.y - m_rect.y) > 0.0001f
            || std::abs(m_lineLayoutCacheRect.width - m_rect.width) > 0.0001f
            || std::abs(m_lineLayoutCacheRect.height - m_rect.height) > 0.0001f;

        if (layoutDirty) {
            for (int i = 0; i < (int)m_allIcons.size(); ++i) {
                m_allIcons[i]->setRect(dynamicIconRect(i));
            }
            m_lineLayoutCacheCount = (int)m_allIcons.size();
            m_lineLayoutCacheOffset = offsetNow;
            m_lineLayoutCacheRect = m_rect;
        }
        return;
    }

    if (m_bumping) {
        positionPage(m_page, m_edgeBump.value());
        if (std::abs(m_edgeBump.value()) < 0.05f && m_edgeBump.target() == 0.f) {
            m_bumping = false;
            positionPage(m_page, 0.f);
        }
    }

    if (!m_sliding)
        return;

    m_slideT += dt;
    const float t = std::clamp(m_slideT / kSlideDuration, 0.f, 1.f);
    const float eased = nxui::Easing::inOutCubic(t);
    const float stride = pageStride();

    m_slideInDx  = (1.f - eased) * stride * (float)m_slideDir;
    m_slideOutDx = m_slideInDx - stride * (float)m_slideDir;
    positionPage(m_page, m_slideInDx);

    if (t >= 1.f) {
        m_sliding = false;
        m_slideInDx = m_slideOutDx = 0.f;
        positionPage(m_page, 0.f);
    }
}

bool IconGrid::emptyUnseen(const GlossyIcon& icon) const { // the case's own slot shows, or the shelf
    return (m_inCase || onShelves()) && icon.entryKind() == GridEntryKind::Empty;
}

// Under each row, but not across a tile that comes from the row below.
void IconGrid::renderShelves(nxui::Renderer& ren, int page, float dx, float opacity) const {
    opacity *= clamp01(m_shelvesIn.value());
    if (!onShelves() || opacity <= 0.f) return;
    const float k = std::clamp(m_cellW / 126.f, 0.7f, 1.2f);
    const auto shade = [&](float light) {
        const auto channel = [light](float v) { return std::min(1.f, v * light + std::max(0.f, light - 1.f) * 0.12f); };
        return nxui::Color(channel(m_shelfColor.r), channel(m_shelfColor.g), channel(m_shelfColor.b), opacity);
    };
    const nxui::Color none(0.f, 0.f, 0.f, 0.f);
    for (int row = 0; row < m_rows; ++row) {
        const float y = m_originY + (row + 1) * m_cellH + row * m_padY;
        std::uint32_t crossed = 0; // the columns
        const int start = page * iconsPerPage();
        const int end = std::min(start + (row + 1) * m_cols, (int)m_allIcons.size());
        for (int i = start; i < end; ++i) {
            const auto& icon = m_allIcons[(std::size_t)i];
            const int local = i - start;
            if (icon && icon->isVisible() && local / m_cols + icon->gridSpanRows() > row + 1)
                crossed |= ((1u << icon->gridSpanColumns()) - 1u) << (local % m_cols);
        }
        for (int column = 0; column < m_cols; ++column) {
            if (crossed >> column & 1u) continue;
            const int first = column;
            while (column + 1 < m_cols && !(crossed >> (column + 1) & 1u)) ++column;
            const float left = m_originX + dx + first * (m_cellW + m_padX) - (first == 0 ? 14.f : m_padX * 0.25f);
            const float right = m_originX + dx + column * (m_cellW + m_padX) + m_cellW
                + (column == m_cols - 1 ? 14.f : m_padX * 0.25f);
            const float width = right - left;
            ren.drawGradientRect({left, y - 34.f * k, width, 34.f * k}, none, {0.f, 0.f, 0.f, 0.16f * opacity});
            ren.drawGradientRect({left, y + 7.f * k, width, 11.f * k}, {0.f, 0.f, 0.f, 0.26f * opacity}, none);
            ren.drawGradientRect({left + 1.f, y - 6.f * k, width - 2.f, 7.f * k}, shade(0.55f), shade(0.8f));
            ren.drawRoundedGradient({left - 2.f, y, width + 4.f, 8.f * k}, shade(1.25f), shade(0.8f), 2.5f);
            ren.drawRoundedRect({left, y + 1.f, width, 1.2f}, {1.f, 1.f, 1.f, 0.35f * opacity}, 0.6f);
        }
    }
}

void IconGrid::renderGridIcon(nxui::Renderer& ren, GlossyIcon& icon) {
    if (emptyUnseen(icon)) return;
    dress(icon);
    icon.render(ren);
    icon.setCartridge(0.f);
}

void IconGrid::renderPageAt(nxui::Renderer& ren, int page, float dx) {
    renderShelves(ren, page, dx, 1.f);
    const int start = page * iconsPerPage();
    const int end   = std::min(start + iconsPerPage(), (int)m_allIcons.size());
    for (int i = start; i < end; ++i) {
        auto& icon = m_allIcons[i];
        const nxui::Rect saved = icon->rect();
        nxui::Rect slot = gridSlotRect(i);
        slot.x += dx;
        icon->setRect(slot);
        renderGridIcon(ren, *icon);
        icon->setRect(saved);
    }
}

void IconGrid::renderDynamicLine(nxui::Renderer& ren) {
    // Focused Posters may rise above the grid band (landscape) — clip to the
    // full layout height so their tops (and rounded corners) are not sheared.
    nxui::Rect clip = m_rect;
    clip.y = 0.f;
    const float layoutH = m_rect.height > m_rect.width + 0.5f ? 1280.f : 720.f;
    clip.height = std::max(m_rect.bottom(), layoutH);
    ren.pushClipRect(clip);

    // The focused index is a linear scan over every icon. Reading it inside the
    // loop made the whole pass quadratic in the installed title count for a
    // value that cannot change while the loop runs.
    const int focusedIndex = focusedGlobalIndex();

    auto& candidates = m_lineRenderScratch;
    candidates.clear();
    candidates.reserve(m_allIcons.size());

    for (int i = 0; i < (int)m_allIcons.size(); ++i) {
        float s = 1.f;
        float a = 1.f;
        float absD = 0.f;
        const nxui::Rect r = dynamicIconRect(i, &s, &a, &absD);
        if (absD > 4.5f && i != focusedIndex) continue;
        const float d = r.center().x - m_rect.center().x;
        candidates.push_back({i, absD, d, s, a, r});
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.absD > rhs.absD;
    });

    for (const auto& c : candidates) {
        auto& icon = m_allIcons[c.index];
        const nxui::Rect savedRect = icon->rect();
        const float savedOp = icon->opacity();

        icon->setRect(c.rect);
        icon->setOpacity(savedOp * c.a);
        dress(*icon, cartridgeTurn(c.index));
        icon->render(ren);
        icon->setCartridge(0.f);

        icon->setRect(savedRect);
        icon->setOpacity(savedOp);
    }

    ren.popClipRect();
}

void IconGrid::renderLayoutMorph(nxui::Renderer& ren) {
    const float t = clamp01(m_layoutMorph.value());
    const int perPage = std::max(1, iconsPerPage());
    const int gridStart = m_layoutMorphPage * perPage;
    const int gridEnd = std::min(gridStart + perPage, (int)m_allIcons.size());

    struct Candidate { int index; float absD; };
    std::vector<Candidate> candidates;
    candidates.reserve(m_allIcons.size());
    for (int i = 0; i < (int)m_allIcons.size(); ++i) {
        if (!m_allIcons[i]) continue;
        float absD = 0.f;
        dynamicIconRect(i, nullptr, nullptr, &absD);
        const bool inGrid = i >= gridStart && i < gridEnd;
        if (!inGrid && absD > 4.5f) continue;
        if (emptyUnseen(*m_allIcons[i])) continue;
        candidates.push_back({i, absD});
    }
    
    // Far icons first so the centred one ends up on top, as in the carousel.
    std::sort(candidates.begin(), candidates.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.absD > rhs.absD; });

    nxui::Rect clip = m_rect;
    clip.y = 0.f;
    clip.height = std::max(m_rect.bottom(), 720.f);
    ren.pushClipRect(clip);
    renderShelves(ren, m_layoutMorphPage, 0.f, 1.f - t);
    for (const auto& c : candidates) {
        auto& icon = m_allIcons[c.index];
        float lineAlpha = 1.f;
        const nxui::Rect lineRect = dynamicIconRect(c.index, nullptr, &lineAlpha);
        const bool inGrid = c.index >= gridStart && c.index < gridEnd;
        const nxui::Rect gridRect = inGrid ? gridSlotRect(c.index) : lineRect;
        const float gridAlpha = inGrid ? 1.f : 0.f;

        const nxui::Rect savedRect = icon->rect();
        const float savedOp = icon->opacity();
        icon->setRect(nxui::Rect::lerp(gridRect, lineRect, t));
        icon->setOpacity(savedOp * nxui::lerpf(gridAlpha, lineAlpha, t));
        dress(*icon, cartridgeTurn(c.index));
        icon->render(ren);
        icon->setCartridge(0.f);
        icon->setRect(savedRect);
        icon->setOpacity(savedOp);
    }
    ren.popClipRect();
}

void IconGrid::render(nxui::Renderer& ren) {
    if (!m_visible || m_opacity <= 0.f) return;

    if (!m_children.empty() && nxui::GlassPanel::effectsEnabled() && ren.gpu().offscreenReady())
        ren.captureToOffscreen(true);

    if (m_layoutMorphing) {
        renderLayoutMorph(ren);
        return;
    }

    if (m_layoutMode == AppLayoutMode::DynamicLine) {
        renderDynamicLine(ren);
        return;
    }

    if (m_sliding || m_bumping) {
        ren.pushClipRect(m_rect);
        if (m_sliding)
            renderPageAt(ren, m_slidePrevPage, m_slideOutDx);
        renderShelves(ren, m_page, m_sliding ? m_slideInDx : m_edgeBump.value(), 1.f);
        for (auto& c : m_children) renderGridIcon(ren, static_cast<GlossyIcon&>(*c));
        ren.popClipRect();
        return;
    }

    renderShelves(ren, m_page, 0.f, 1.f);
    for (auto& c : m_children) renderGridIcon(ren, static_cast<GlossyIcon&>(*c));
}

void IconGrid::onRender(nxui::Renderer&) {
}
