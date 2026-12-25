#include "ColorPalette.hpp"
#include "FolderPalette.hpp"
#include "MaterialIcon.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace colors = switchu::folders;

namespace {

constexpr int kFirstLine = 0, kBaseLine = 1, kVividLine = 2, kMineLine = 3, kBarLine = 4;
constexpr int kBarSteps[3] = {36, 20, 20};
constexpr const char* kBarNames[3][2] = {{"folder.color_hue", "Hue"},
                                         {"folder.color_saturation", "Saturation"},
                                         {"folder.color_brightness", "Brightness"}};

std::string tr(const char* key, const char* fallback) { return nxui::I18n::instance().tr(key, fallback); }

const std::vector<int>& namedColors() {
    // Two of real cases and cartridges, that no bar gives exactly, and the vivid ones.
    static const std::vector<int> kNamed = [] {
        std::vector<int> all;
        for (int i = 0; i < colors::kFolderColorCount; ++i) all.push_back(i);
        for (const int rgb : {0xECECEF, 0x1C1C1F, 0x0062FF, 0x00C424, 0xFFD400, 0xFF6200, 0xEB0014, 0xFF0A8C, 0x7A0DFF})
            all.push_back(colors::kCustomColorFlag | rgb);
        return all;
    }();
    return kNamed;
}
static_assert(colors::kFolderColorCount + 2 == ColorPalette::kBaseColors);

template <class List>
bool has(const List& list, int value) { return std::find(list.begin(), list.end(), value) != list.end(); }

void drawFitted(nxui::Renderer& ren, nxui::Font* font, const std::string& text, const nxui::Rect& box, float scale,
                const nxui::Color& color, bool centred) {
    if (!font || text.empty()) return;
    const nxui::Vec2 size = font->measure(text);
    scale = std::min(scale, box.width / std::max(1.f, size.x));
    ren.drawText(text, {centred ? box.center().x - size.x * scale * 0.5f : box.x,
                        box.center().y - size.y * scale * 0.5f}, font, color, scale);
}

} // namespace

ColorPalette::Choices ColorPalette::withNamed(Choices choices) {
    constexpr const char* kNames[kBaseColors][2] = {
        {"folder.color_blue", "Blue"}, {"folder.color_green", "Green"}, {"folder.color_yellow", "Yellow"},
        {"folder.color_orange", "Orange"}, {"folder.color_red", "Red"}, {"folder.color_pink", "Pink"},
        {"folder.color_purple", "Purple"}, {"folder.color_gray", "Gray"}, {"folder.color_white", "White"},
        {"folder.color_black", "Black"}};
    const auto& named = namedColors();
    for (std::size_t i = 0; i < named.size(); ++i) {
        const bool vivid = i >= kBaseColors; // of the same names
        const auto& name = kNames[vivid ? i - kBaseColors : i];
        choices.emplace_back(named[i], tr(name[0], name[1]) + (vivid ? " " + tr("folder.color_vivid", "(vivid)") : ""));
    }
    return choices;
}

std::string ColorPalette::nameOf(const Choices& first, int value) {
    for (const auto& [choice, name] : withNamed(first))
        if (choice == value) return name;
    return has(s_mine, value) ? tr("palette.mine_one", "One of yours") : tr("folder.color_custom", "Custom");
}

void ColorPalette::open(Request request, const nxui::Rect& room) {
    m_request = std::move(request);
    m_open = true;
    m_dragging = -1;
    m_touchSeen = false;
    m_reveal.set(1.f, 0.18f, nxui::Easing::outCubic);
    readBars();
    layout(room);
    focusOn(m_request.value);
}

void ColorPalette::close(bool animated) {
    m_open = false;
    m_dragging = -1;
    if (animated) m_reveal.set(0.f, 0.14f, nxui::Easing::outCubic);
    else m_reveal.setImmediate(0.f);
}

void ColorPalette::readBars() {
    if (m_request.value < 0 && !m_request.colorOf) return; // they stay where they were
    const nxui::Color now = m_request.value >= 0 ? colors::colorForIndex(m_request.value)
                                                 : m_request.colorOf(m_request.value);
    const float hue = m_hsv[0];
    colors::colorToHsv(now, m_hsv[0], m_hsv[1], m_hsv[2]);
    if (m_hsv[1] <= 0.01f) m_hsv[0] = hue;
}

void ColorPalette::layout(const nxui::Rect& room) {
    m_room = room;
    constexpr float kPad = 24.f, kGap = 24.f, kTitle = 44.f, kPills = 52.f, kLabel = 34.f, kBar = 44.f, kBarName = 118.f;
    const bool upright = room.height > room.width;
    const float width = std::min(room.width - 24.f, upright ? 640.f : 880.f);
    const float across = width - kPad * 2.f;
    const float left = upright ? across : std::min(300.f, across * 0.36f);
    const float rightW = upright ? across : across - left - kGap;
    const float cell = std::min(56.f, rightW / static_cast<float>(kBaseColors));
    const float pills = m_request.first.empty() ? 0.f : kPills;
    const float right = pills + cell * 2.f + kLabel + cell + 10.f + kBar * 3.f;
    const float previewH = upright ? std::clamp(room.height - 24.f - kPad * 2.f - kTitle - kGap - right, 80.f, 320.f) : right;
    const float height = kPad * 2.f + kTitle + right + (upright ? previewH + kGap : 0.f);
    m_card = {room.center().x - width * 0.5f, room.center().y - height * 0.5f, width, height};
    m_preview = {m_card.x + kPad, m_card.y + kPad + kTitle, left, previewH};
    const float x = upright ? m_preview.x : m_preview.right() + kGap;
    float y = upright ? m_preview.bottom() + kGap : m_preview.y;
    m_right = {x, y, rightW, right};

    m_cells.clear();
    if (!m_request.first.empty()) {
        const float count = static_cast<float>(m_request.first.size());
        const float pill = std::min(220.f, (rightW - 8.f * (count - 1.f)) / count);
        float px = x;
        for (const auto& [value, name] : m_request.first) {
            m_cells.push_back({Kind::First, kFirstLine, value, {px, y, pill, kPills - 12.f}});
            px += pill + 8.f;
        }
        y += kPills;
    }
    const auto swatch = [&](int column) {
        return nxui::Rect{x + cell * static_cast<float>(column), y, cell, cell}.shrunk(4.f);
    };
    const auto& named = namedColors();
    for (int i = 0; i < static_cast<int>(named.size()); ++i) {
        const bool vivid = i >= kBaseColors;
        if (i == kBaseColors) y += cell;
        m_cells.push_back({Kind::Named, vivid ? kVividLine : kBaseLine, named[static_cast<std::size_t>(i)],
                           swatch(vivid ? i - kBaseColors : i)});
    }
    y += cell;
    m_mineLabel = {x, y, rightW, kLabel};
    y += kLabel;
    int column = 0;
    for (const int value : s_mine) m_cells.push_back({Kind::Mine, kMineLine, value, swatch(column++)});
    if (s_mine.size() < kMaxMine) m_cells.push_back({Kind::Add, kMineLine, 0, swatch(column)});
    y += cell + 10.f;
    for (int i = 0; i < 3; ++i) {
        m_cells.push_back({Kind::Bar, kBarLine + i, i, {x + kBarName, y + (kBar - 18.f) * 0.5f, rightW - kBarName - 12.f, 18.f}});
        y += kBar;
    }
    // By touch, what X does.
    m_remove = has(s_mine, m_request.value) ? nxui::Rect{x + rightW - 130.f, m_mineLabel.y + 2.f, 130.f, kLabel - 6.f}
                                            : nxui::Rect{};
    m_at = std::min(m_at, m_cells.size() - 1);
}

const ColorPalette::Cell* ColorPalette::focused() const {
    return m_at < m_cells.size() ? &m_cells[m_at] : nullptr;
}

void ColorPalette::focusOn(int value) {
    const auto cell = std::find_if(m_cells.begin(), m_cells.end(), [value](const Cell& c) {
        return c.kind != Kind::Add && c.kind != Kind::Bar && c.value == value;
    });
    const auto bar = std::find_if(m_cells.begin(), m_cells.end(), [](const Cell& c) { return c.kind == Kind::Bar; });
    m_at = static_cast<std::size_t>((cell != m_cells.end() ? cell : bar) - m_cells.begin());
    m_column = m_cells[m_at].kind == Kind::Bar ? m_right.x : m_cells[m_at].rect.center().x;
}

bool ColorPalette::onSlider() const { return m_open && focused() && focused()->kind == Kind::Bar; }
bool ColorPalette::onMine() const { return m_open && focused() && focused()->kind == Kind::Mine; }

nxui::Rect ColorPalette::focusRect() const {
    const Cell* cell = focused();
    if (!cell) return {};
    return cell->kind == Kind::Bar ? nxui::Rect{m_right.x - 6.f, cell->rect.y - 11.f, m_right.width + 12.f, 40.f}
                                   : cell->rect.expanded(4.f);
}

ColorPalette::Did ColorPalette::step(int columns, int rows) {
    const Cell* cell = focused();
    if (!m_open || !cell) return Did::Nothing;
    if (columns != 0 && cell->kind == Kind::Bar) {
        const float before = m_hsv[static_cast<std::size_t>(cell->value)];
        const auto steps = static_cast<float>(kBarSteps[cell->value]);
        const float next = std::clamp((std::round(before * steps) + static_cast<float>(columns)) / steps, 0.f, 1.f);
        if (next == before) return Did::Nothing;
        slideTo(cell->value, next);
        return Did::Slid;
    }
    if (columns != 0) { // around its line
        const int count = static_cast<int>(m_cells.size()), line = cell->line;
        int at = static_cast<int>(m_at);
        do at = (at + columns + count) % count;
        while (m_cells[static_cast<std::size_t>(at)].line != line);
        if (at == static_cast<int>(m_at)) return Did::Nothing;
        m_at = static_cast<std::size_t>(at);
        m_column = m_cells[m_at].rect.center().x;
        return Did::Moved;
    }
    // The nearest one of the next line there is.
    for (int line = cell->line + rows; line >= kFirstLine && line < kBarLine + 3; line += rows) {
        int nearest = -1;
        const auto away = [this](int i) { return std::abs(m_cells[static_cast<std::size_t>(i)].rect.center().x - m_column); };
        for (int i = 0; i < static_cast<int>(m_cells.size()); ++i)
            if (m_cells[static_cast<std::size_t>(i)].line == line && (nearest < 0 || away(i) < away(nearest))) nearest = i;
        if (nearest < 0) continue;
        m_at = static_cast<std::size_t>(nearest);
        return Did::Moved;
    }
    return Did::Nothing;
}

void ColorPalette::choose(int value) {
    m_request.value = value;
    readBars();
    layout(m_room);
    if (m_request.set) m_request.set(value);
}

void ColorPalette::slideTo(int bar, float value) {
    m_hsv[static_cast<std::size_t>(bar)] = value;
    m_request.value = colors::packCustomColor(colors::hsvToColor(m_hsv[0], m_hsv[1], m_hsv[2]));
    layout(m_room);
    if (m_request.set) m_request.set(m_request.value);
}

bool ColorPalette::canAdd() const {
    return colors::isCustomColor(m_request.value) && m_request.value >= 0 && !has(namedColors(), m_request.value)
        && !has(s_mine, m_request.value)
        && std::none_of(m_request.first.begin(), m_request.first.end(),
                        [this](const auto& choice) { return choice.first == m_request.value; });
}

ColorPalette::Did ColorPalette::press() {
    const Cell* cell = focused();
    if (!m_open || !cell) return Did::Nothing;
    if (cell->kind == Kind::Add) {
        if (!canAdd()) return Did::Nothing;
        s_mine.push_back(m_request.value); // where the + was
        layout(m_room);
        if (s_mineChanged) s_mineChanged();
        return Did::Changed;
    }
    if (cell->kind == Kind::Bar || cell->value == m_request.value) {
        close();
        return Did::Closed;
    }
    choose(cell->value);
    return Did::Changed;
}

ColorPalette::Did ColorPalette::remove() {
    if (!onMine()) return Did::Nothing;
    std::erase(s_mine, focused()->value); // what has it keeps it
    layout(m_room);
    if (s_mineChanged) s_mineChanged();
    return Did::Changed;
}

ColorPalette::Did ColorPalette::touch(nxui::Input& input) {
    if (!m_open) return Did::Nothing;
    const float x = input.touchX(), y = input.touchY();
    const auto drag = [&]() {
        const auto& track = m_cells[m_at].rect;
        const float value = std::round(std::clamp((x - track.x) / std::max(1.f, track.width), 0.f, 1.f) * 100.f) / 100.f;
        if (value == m_hsv[static_cast<std::size_t>(m_dragging)]) return Did::Nothing;
        slideTo(m_dragging, value);
        return Did::Slid;
    };
    if (input.touchDown()) {
        m_touchSeen = true;
        for (std::size_t i = 0; i < m_cells.size(); ++i) {
            if (m_cells[i].kind != Kind::Bar || !m_cells[i].rect.expanded(13.f).contains(x, y)) continue;
            m_at = i;
            m_dragging = m_cells[i].value;
            return drag();
        }
        return Did::Nothing;
    }
    if (input.isTouching() && m_dragging >= 0) return drag();
    // (a release without its press is the one that opened this)
    if (!input.touchUp() || !m_touchSeen) return Did::Nothing;
    m_touchSeen = false;
    if (std::exchange(m_dragging, -1) >= 0) return Did::Nothing;
    const float dx = input.touchDeltaX(), dy = input.touchDeltaY();
    if (dx * dx + dy * dy > 400.f) return Did::Nothing;
    if (!m_card.contains(x, y)) {
        close();
        return Did::Closed;
    }
    if (m_remove.width > 0.f && m_remove.contains(x, y)) {
        focusOn(m_request.value);
        return remove();
    }
    for (std::size_t i = 0; i < m_cells.size(); ++i) {
        const Cell& cell = m_cells[i];
        if (cell.kind == Kind::Bar || !cell.rect.expanded(4.f).contains(x, y)) continue;
        m_at = i;
        m_column = cell.rect.center().x;
        return cell.kind != Kind::Add && cell.value == m_request.value ? Did::Moved : press();
    }
    return Did::Nothing;
}

std::string ColorPalette::describe() const {
    const Cell* cell = focused();
    if (!cell) return m_request.title;
    if (cell->kind == Kind::Add) return tr("palette.add", "Save this color");
    if (cell->kind == Kind::Bar) {
        const auto bar = static_cast<std::size_t>(cell->value);
        return tr(kBarNames[bar][0], kBarNames[bar][1]) + ", " + std::to_string(std::lround(m_hsv[bar] * 100.f)) + " "
            + tr("accessibility.value.percent", "percent");
    }
    return nameOf(m_request.first, cell->value)
        + (cell->value == m_request.value ? ", " + tr("common.active", "Active") : std::string());
}

void ColorPalette::drawSwatch(nxui::Renderer& ren, const nxui::Rect& rect, const nxui::Color& color, bool chosen,
                              const nxui::Theme* theme, float opacity) {
    const float radius = rect.width * 0.28f;
    const nxui::Color ink = theme ? theme->textPrimary : nxui::Color::white();
    ren.drawRoundedRect(rect, color.withAlpha(opacity), radius);
    ren.drawRoundedRectOutline(rect, ink.withAlpha(0.28f * opacity), radius, 1.f);
    if (chosen)
        ren.drawRoundedRectOutline(rect.expanded(3.f), (theme ? theme->cursorNormal : ink).withAlpha(opacity),
                                   radius + 3.f, 2.5f);
}

void ColorPalette::render(nxui::Renderer& ren, const nxui::Rect& room, const Style& style, float opacity) {
    const float reveal = m_reveal.value();
    if (reveal <= 0.01f || !style.theme) return;
    layout(room);
    const nxui::Theme& theme = *style.theme;
    const float a = opacity * reveal;
    ren.drawRoundedRect({m_card.x, m_card.y + 6.f, m_card.width, m_card.height}, nxui::Color(0.f, 0.f, 0.f, 0.22f * a), 24.f);
    ren.drawRoundedRect(m_card, theme.panelBase.withAlpha(a), 24.f);
    ren.drawRoundedRectOutline(m_card, theme.panelBorder.withAlpha(0.6f * a), 24.f, 1.2f);
    const auto primary = theme.textPrimary.withAlpha(a), secondary = theme.textSecondary.withAlpha(a);

    drawFitted(ren, style.font, m_request.title, {m_card.x + 24.f, m_card.y + 18.f, m_card.width - 48.f, 40.f}, 1.f, primary, false);

    // The thing itself and, under it, the name of what it has.
    ren.drawRoundedRect(m_preview, theme.panelBorder.withAlpha(0.16f * a), 18.f);
    if (m_request.preview)
        m_request.preview(ren, {m_preview.x + 16.f, m_preview.y + 16.f, m_preview.width - 32.f, m_preview.height - 62.f}, theme, a);
    drawFitted(ren, style.small, nameOf(m_request.first, m_request.value),
               {m_preview.x + 12.f, m_preview.bottom() - 42.f, m_preview.width - 24.f, 34.f}, 0.86f, primary, true);

    drawFitted(ren, style.small, tr("palette.mine", "My colors"), {m_mineLabel.x, m_mineLabel.y, m_mineLabel.width - 140.f, m_mineLabel.height},
               0.78f, secondary, false);
    if (m_remove.width > 0.f) {
        ren.drawRoundedRect(m_remove, theme.panelBorder.withAlpha(0.22f * a), m_remove.height * 0.5f);
        drawFitted(ren, style.small, tr("palette.remove", "Remove"), m_remove.shrunk(6.f), 0.72f, primary, true);
    }
    for (const Cell& cell : m_cells) {
        const bool chosen = cell.value == m_request.value;
        switch (cell.kind) {
            case Kind::First: {
                const float radius = cell.rect.height * 0.5f;
                ren.drawRoundedRect(cell.rect, (chosen ? theme.cursorNormal.withAlpha(0.22f * a)
                                                       : theme.panelBorder.withAlpha(0.18f * a)), radius);
                if (chosen) ren.drawRoundedRectOutline(cell.rect, theme.cursorNormal.withAlpha(a), radius, 2.5f);
                const auto name = std::find_if(m_request.first.begin(), m_request.first.end(),
                                               [&cell](const auto& choice) { return choice.first == cell.value; });
                nxui::Rect text{cell.rect.x + 14.f, cell.rect.y, cell.rect.width - 28.f, cell.rect.height};
                if (cell.value >= 0 || m_request.colorOf) { // it has a colour too
                    const nxui::Color color = cell.value >= 0 ? colors::colorForIndex(cell.value) : m_request.colorOf(cell.value);
                    drawSwatch(ren, {cell.rect.x + 11.f, cell.rect.center().y - 9.f, 18.f, 18.f}, color, false, &theme, a);
                    text = {cell.rect.x + 36.f, cell.rect.y, cell.rect.width - 46.f, cell.rect.height};
                }
                drawFitted(ren, style.small, name->second, text, 0.80f, primary, false);
                break;
            }
            case Kind::Named:
            case Kind::Mine: drawSwatch(ren, cell.rect, colors::colorForIndex(cell.value), chosen, &theme, a); break;
            case Kind::Add: {
                const float ink = canAdd() ? 0.9f : 0.3f;
                ren.drawRoundedRectOutline(cell.rect, theme.textSecondary.withAlpha(ink * a), cell.rect.width * 0.28f, 1.8f);
                const nxui::Vec2 mid = cell.rect.center();
                ren.drawRoundedRect({mid.x - 8.f, mid.y - 1.5f, 16.f, 3.f}, theme.textPrimary.withAlpha(ink * a), 1.5f);
                ren.drawRoundedRect({mid.x - 1.5f, mid.y - 8.f, 3.f, 16.f}, theme.textPrimary.withAlpha(ink * a), 1.5f);
                break;
            }
            case Kind::Bar: {
                const auto bar = static_cast<std::size_t>(cell.value);
                drawFitted(ren, style.small, tr(kBarNames[bar][0], kBarNames[bar][1]),
                           {m_right.x, cell.rect.y - 8.f, cell.rect.x - m_right.x - 14.f, 34.f}, 0.78f, secondary, false);
                const auto at = [&](float t) {
                    if (bar == 0) return colors::hsvToColor(t, 0.85f, 0.95f);
                    return colors::hsvToColor(m_hsv[0], bar == 1 ? t : m_hsv[1], bar == 2 ? t : m_hsv[2]);
                };
                // Its ends round, the rest in stripes.
                constexpr int kStripes = 28;
                const nxui::Rect& track = cell.rect;
                const float r = track.height * 0.5f, stripe = (track.width - track.height) / kStripes;
                ren.drawCircle({track.x + r, track.center().y}, r, at(0.f).withAlpha(a));
                ren.drawCircle({track.right() - r, track.center().y}, r, at(1.f).withAlpha(a));
                for (int i = 0; i < kStripes; ++i)
                    ren.drawRect({track.x + r + stripe * static_cast<float>(i), track.y, stripe + 0.6f, track.height},
                                 at((static_cast<float>(i) + 0.5f) / kStripes).withAlpha(a));
                const nxui::Vec2 knob{track.x + m_hsv[bar] * track.width, track.center().y};
                ren.drawCircle(knob, 14.5f, nxui::Color(0.f, 0.f, 0.f, 0.30f * a));
                ren.drawCircle(knob, 13.f, nxui::Color::white().withAlpha(a));
                ren.drawCircle(knob, 10.f, at(m_hsv[bar]).withAlpha(a));
                break;
            }
        }
    }
}
