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

// From the top down. The buttons are over it all: going to them changes nothing.
constexpr int kButtonLine = -3, kVersionLine = -2, kShapeLine = -1;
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
    m_bars = false;
    m_versions.assign(m_request.look ? m_request.look->versions.size() : 0, -1);
    m_upFrom.reset();
    m_loose = m_request.look && canAdd() ? m_request.value : -1;
    m_reveal.set(1.f, 0.18f, nxui::Easing::outCubic);
    readBars();
    layout(room);
    if (m_request.look && !m_request.look->shapes.empty()) focusShape();
    else focusOn(m_request.value);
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

bool ColorPalette::colored() const {
    return !m_request.look || !m_request.look->colored || m_request.look->colored(m_request.look->shape);
}

int ColorPalette::familyOf(int shape) const {
    if (m_request.look)
        for (std::size_t i = 0; i < m_request.look->versions.size(); ++i)
            for (const auto& [version, name] : m_request.look->versions[i])
                if (version == shape) return static_cast<int>(i);
    return -1;
}

void ColorPalette::layout(const nxui::Rect& room) {
    m_room = room;
    const int family = familyOf(shape());
    if (family >= 0) m_versions[static_cast<std::size_t>(family)] = shape();
    const Look* look = m_request.look ? &*m_request.look : nullptr;
    constexpr float kPad = 24.f, kGap = 24.f, kTitle = 44.f, kPills = 52.f, kLabel = 34.f, kBar = 44.f, kBarName = 118.f,
                    kTopLabel = 28.f;
    const bool upright = room.height > room.width;
    const float width = std::min(room.width - 24.f, upright ? 640.f : look ? 1040.f : 880.f);
    const float across = width - kPad * 2.f;
    const float left = upright ? across : std::min(look ? 340.f : 300.f, across * 0.36f);
    const float rightW = upright ? across : across - left - kGap;
    const float cell = std::min(look ? 62.f : 56.f, rightW / static_cast<float>(kBaseColors));
    const float pills = m_request.first.empty() ? 0.f : kPills;
    // A Look's shapes and, in their place, its bars.
    const int shapes = look ? static_cast<int>(look->shapes.size()) : 0;
    // (all in one line: down from any of them are the colours, not another shape)
    const float shapeH = shapes > 6 ? 100.f : 88.f;
    const float top = !look ? 0.f : std::max(shapes > 0 ? kTopLabel + shapeH : 0.f,
                                             m_bars ? kTopLabel + kBar * 3.f + 10.f : 0.f);
    const float colorLabel = shapes > 0 ? kLabel : 0.f;
    // (the room of the colours stays, whichever shape it is)
    const bool anyColored = !look || !look->colored || shapes == 0
        || std::any_of(look->shapes.begin(), look->shapes.end(), [look](const auto& s) { return look->colored(s.first); });
    float right = top + (anyColored ? colorLabel + pills + cell * 2.f + kLabel + cell : 0.f);
    if (!look) right += 10.f + kBar * 3.f;
    else if (!upright) right = std::max(right, 300.f);
    const float previewH = upright ? std::clamp(room.height - 24.f - kPad * 2.f - kTitle - kGap - right, 80.f, 320.f) : right;
    const float height = kPad * 2.f + kTitle + right + (upright ? previewH + kGap : 0.f);
    m_card = {room.center().x - width * 0.5f, room.center().y - height * 0.5f, width, height};
    m_preview = {m_card.x + kPad, m_card.y + kPad + kTitle, left, previewH};
    const float x = upright ? m_preview.x : m_preview.right() + kGap;
    float y = upright ? m_preview.bottom() + kGap : m_preview.y;
    m_right = {x, y, rightW, right};

    m_cells.clear();
    m_topLabel = m_colorLabel = m_mineLabel = m_remove = {};
    const auto bars = [&](float from) {
        for (int i = 0; i < 3; ++i)
            m_cells.push_back({Kind::Bar, kBarLine + i, i, {x + kBarName, from + kBar * static_cast<float>(i) + (kBar - 18.f) * 0.5f,
                                                            rightW - kBarName - 12.f, 18.f}});
    };
    if (top > 0.f) m_topLabel = {x, y, rightW, kTopLabel};
    if (m_bars) {
        bars(y + kTopLabel);
    } else {
        const float wide = rightW / static_cast<float>(std::max(shapes, 6));
        for (int i = 0; i < shapes; ++i) { // in the middle
            const int its = look->shapes[static_cast<std::size_t>(i)].first;
            const int of = familyOf(its), last = of < 0 ? -1 : m_versions[static_cast<std::size_t>(of)];
            m_cells.push_back({Kind::Shape, kShapeLine, last >= 0 ? last : its,
                               nxui::Rect{x + (rightW - wide * static_cast<float>(shapes)) * 0.5f + wide * static_cast<float>(i),
                                          y + kTopLabel, wide, shapeH}.shrunk(3.f)});
        }
    }
    // The buttons, at the right of the title. The versions go in the line of the
    // label; last in the list, as they come and go.
    const auto finish = [&, labelY = y]() {
        const float button = std::min(232.f, across * 0.31f);
        m_title = {m_card.x + kPad, m_card.y + 18.f, across, 40.f};
        for (const auto& [kind, has] : {std::pair{Kind::All, canApplyAll()}, std::pair{Kind::Art, canChangeArt()}}) {
            if (!has) continue;
            m_cells.push_back({kind, kButtonLine, 0, {m_title.right() - button, m_card.y + 16.f, button, 36.f}});
            m_title.width -= button + 10.f;
        }
        // (from left to right, as the D-pad goes)
        if (canApplyAll() && canChangeArt()) std::swap(m_cells[m_cells.size() - 1], m_cells[m_cells.size() - 2]);
        if (!m_bars && family >= 0) {
            const Choices& versions = look->versions[static_cast<std::size_t>(family)];
            const float count = static_cast<float>(versions.size());
            const float pill = std::min(132.f, (rightW - 84.f) / count - 6.f);
            float px = x + rightW - (pill + 6.f) * count + 6.f;
            m_topLabel.width = px - 8.f - x;
            for (const auto& [version, name] : versions) {
                m_cells.push_back({Kind::Version, kVersionLine, version, {px, labelY - 8.f, pill, 32.f}});
                px += pill + 6.f;
            }
        }
        m_at = std::min(m_at, m_cells.size() - 1);
    };
    y += top;
    if (!colored()) {
        finish();
        return;
    }
    if (colorLabel > 0.f) m_colorLabel = {x, y, rightW, colorLabel};
    y += colorLabel;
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
    const auto swatch = [&](int column, float wide) {
        return nxui::Rect{x + wide * static_cast<float>(column), y + (cell - wide) * 0.5f, wide, wide}.shrunk(4.f);
    };
    const auto& named = namedColors();
    for (int i = 0; i < static_cast<int>(named.size()); ++i) {
        const bool vivid = i >= kBaseColors;
        if (i == kBaseColors) y += cell;
        m_cells.push_back({Kind::Named, vivid ? kVividLine : kBaseLine, named[static_cast<std::size_t>(i)],
                           swatch(vivid ? i - kBaseColors : i, cell)});
    }
    y += cell;
    m_mineLabel = {x, y, rightW, kLabel};
    y += kLabel;
    const bool loose = m_loose >= 0 && !has(s_mine, m_loose), add = !m_bars && (look || s_mine.size() < kMaxMine);
    const float mine = std::min(cell, rightW / static_cast<float>(std::max<std::size_t>(1, s_mine.size() + loose + add)));
    int column = 0;
    for (const int value : s_mine) m_cells.push_back({Kind::Mine, kMineLine, value, swatch(column++, mine)});
    if (loose) m_cells.push_back({Kind::Named, kMineLine, m_loose, swatch(column++, mine)});
    if (add) m_cells.push_back({Kind::Add, kMineLine, 0, swatch(column, mine)});
    if (!look) bars(y + cell + 10.f);
    // By touch, what X does.
    m_remove = has(s_mine, m_request.value) ? nxui::Rect{x + rightW - 130.f, m_mineLabel.y + 2.f, 130.f, kLabel - 6.f}
                                            : nxui::Rect{};
    finish();
}

const ColorPalette::Cell* ColorPalette::focused() const {
    return m_at < m_cells.size() ? &m_cells[m_at] : nullptr;
}

void ColorPalette::focusOn(int value) {
    const auto cell = std::find_if(m_cells.begin(), m_cells.end(), [value](const Cell& c) {
        return (c.kind == Kind::First || c.kind == Kind::Named || c.kind == Kind::Mine) && c.value == value;
    });
    const auto bar = std::find_if(m_cells.begin(), m_cells.end(), [](const Cell& c) { return c.kind == Kind::Bar; });
    const auto at = cell != m_cells.end() ? cell : bar != m_cells.end() ? bar : m_cells.begin();
    m_at = static_cast<std::size_t>(at - m_cells.begin());
    m_column = m_cells[m_at].kind == Kind::Bar ? m_right.x : m_cells[m_at].rect.center().x;
}

void ColorPalette::focusShape() {
    const auto at = std::find_if(m_cells.begin(), m_cells.end(),
                                 [this](const Cell& c) { return c.kind == Kind::Shape && c.value == shape(); });
    m_at = at == m_cells.end() ? 0 : static_cast<std::size_t>(at - m_cells.begin());
    m_column = m_cells[m_at].rect.center().x;
}

void ColorPalette::land() {
    const Cell cell = *focused();
    if (cell.line == kButtonLine) return;
    if (cell.kind == Kind::Shape || cell.kind == Kind::Version) {
        m_request.look->shape = cell.value;
        layout(m_room);
    } else if (cell.kind != Kind::Add && cell.kind != Kind::Bar && cell.value != m_request.value) {
        choose(cell.value);
    }
}

bool ColorPalette::openBars() {
    if (!canOpenBars()) return false;
    m_before = m_request.value;
    m_bars = true;
    m_upFrom.reset();
    readBars();
    const bool grey = m_hsv[1] < 0.15f; // the hue would do nothing
    if (grey) m_hsv[1] = 0.65f, m_hsv[2] = std::max(m_hsv[2], 0.75f);
    if (grey || m_request.value < 0) slideTo(0, m_hsv[0]); // the colour they show
    layout(m_room);
    m_at = static_cast<std::size_t>(std::find_if(m_cells.begin(), m_cells.end(), [](const Cell& c) { return c.kind == Kind::Bar; })
                                    - m_cells.begin());
    m_column = m_right.x;
    return true;
}

// Done with them: it is one of the player's, while there is room.
void ColorPalette::closeBars() {
    if (canAdd()) {
        if (s_mine.size() < kMaxMine) {
            s_mine.push_back(m_request.value);
            if (s_mineChanged) s_mineChanged();
        } else {
            m_loose = m_request.value;
        }
    }
    m_bars = false;
    layout(m_room);
    focusOn(m_request.value);
}

bool ColorPalette::back() {
    if (!m_bars) return false;
    m_bars = false;
    choose(m_before);
    focusOn(m_before);
    return true;
}

bool ColorPalette::onSlider() const { return m_open && focused() && focused()->kind == Kind::Bar; }
bool ColorPalette::onMine() const { return m_open && focused() && focused()->kind == Kind::Mine; }

nxui::Rect ColorPalette::focusRect() const {
    const Cell* cell = focused();
    if (!cell) return {};
    if (cell->kind == Kind::Shape) return cell->rect;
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
    const bool look = m_request.look.has_value(), onShape = cell->line < kFirstLine;
    if (columns != 0) { // around its line
        const int count = static_cast<int>(m_cells.size()), line = cell->line;
        int at = static_cast<int>(m_at);
        do at = (at + columns + count) % count;
        while (m_cells[static_cast<std::size_t>(at)].line != line);
        if (at == static_cast<int>(m_at)) return Did::Nothing;
        m_at = static_cast<std::size_t>(at);
        m_column = m_cells[m_at].rect.center().x;
        m_upFrom.reset();
        if (look) land();
        return Did::Moved;
    }
    // Up to the shapes it goes through other colours: it keeps the one it had.
    if (std::exchange(m_rest, 0.f) > 0.5f || rows > 0) m_upFrom.reset();
    if (rows < 0 && !onShape && !m_upFrom) m_upFrom = m_request.value;
    // The nearest one of the next line there is.
    for (int line = cell->line + rows; line >= (m_bars ? kBarLine : kButtonLine) && line < kBarLine + 3; line += rows) {
        int nearest = -1;
        const auto away = [this](int i) { return std::abs(m_cells[static_cast<std::size_t>(i)].rect.center().x - m_column); };
        for (int i = 0; i < static_cast<int>(m_cells.size()); ++i)
            if (m_cells[static_cast<std::size_t>(i)].line == line && (nearest < 0 || away(i) < away(nearest))) nearest = i;
        if (nearest < 0) continue;
        if (line == kVersionLine || line == kShapeLine) // the one it has
            for (int i = 0; i < static_cast<int>(m_cells.size()); ++i)
                if (const Cell& c = m_cells[static_cast<std::size_t>(i)]; c.line == line && c.value == shape()) nearest = i;
        const bool toShape = line < kFirstLine;
        if (look && toShape != onShape) { // to the one it has
            if (toShape && m_upFrom) choose(*m_upFrom);
            m_upFrom.reset();
            if (toShape) focusShape();
            else focusOn(m_request.value);
            return Did::Moved;
        }
        m_at = static_cast<std::size_t>(nearest);
        if (look) land();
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
    if (m_request.look) {
        if (cell->line == kButtonLine) return cell->kind == Kind::Art ? Did::Art : Did::All;
        if (cell->kind == Kind::Add) return openBars() ? Did::Changed : Did::Nothing;
        if (cell->kind == Kind::Bar) {
            closeBars();
            return Did::Changed;
        }
        close();
        return Did::Closed;
    }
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
    if (m_request.look) m_loose = m_request.value;
    layout(m_room);
    if (m_request.look) focusOn(m_request.value);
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
    if (!m_card.contains(x, y) || (m_request.look && m_preview.contains(x, y))) {
        if (m_bars) {
            closeBars();
            return Did::Changed;
        }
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
        m_upFrom.reset();
        if (m_request.look && cell.kind != Kind::Add && cell.line != kButtonLine) {
            land();
            return Did::Moved;
        }
        return cell.kind != Kind::Add && cell.value == m_request.value ? Did::Moved : press();
    }
    return Did::Nothing;
}

std::string ColorPalette::describe() const {
    const Cell* cell = focused();
    if (!cell) return m_request.title;
    if (cell->kind == Kind::Shape || cell->kind == Kind::Version) return lookName();
    if (cell->line == kButtonLine) return cell->kind == Kind::Art ? artName() : tr(m_request.look->applyAllKey, "Apply to all");
    if (cell->kind == Kind::Add)
        return m_request.look ? tr("palette.create", "Create a color") : tr("palette.add", "Save this color");
    if (cell->kind == Kind::Bar) {
        const auto bar = static_cast<std::size_t>(cell->value);
        return tr(kBarNames[bar][0], kBarNames[bar][1]) + ", " + std::to_string(std::lround(m_hsv[bar] * 100.f)) + " "
            + tr("accessibility.value.percent", "percent");
    }
    return nameOf(m_request.first, cell->value)
        + (cell->value == m_request.value ? ", " + tr("common.active", "Active") : std::string());
}

std::string ColorPalette::artName() const {
    const auto& logos = m_request.look->logoShapes;
    return std::find(logos.begin(), logos.end(), shape()) != logos.end() ? tr("palette.change_logo", "Change the logo")
                                                                         : tr("palette.change_art", "Change the cover");
}

// What it has: its shape and its colour.
std::string ColorPalette::lookName() const {
    std::string name;
    if (m_request.look) {
        const int family = familyOf(shape());
        for (const auto& [listed, its] : m_request.look->shapes)
            if (family >= 0 ? familyOf(listed) == family : listed == shape()) name = its;
        if (family >= 0)
            for (const auto& [version, its] : m_request.look->versions[static_cast<std::size_t>(family)])
                if (version == shape()) name = name.find(its) != std::string::npos ? its : name + " · " + its; // "DS", of "3DS"
    }
    if (!colored()) return name;
    return (name.empty() ? name : name + " · ") + nameOf(m_request.first, m_request.value);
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

    drawFitted(ren, style.font, m_request.title, m_title, 1.f, primary, false);

    // The thing itself and, under it, the name of what it has.
    ren.drawRoundedRect(m_preview, theme.panelBorder.withAlpha(0.16f * a), 18.f);
    if (m_request.preview)
        m_request.preview(ren, {m_preview.x + 16.f, m_preview.y + 16.f, m_preview.width - 32.f, m_preview.height - 62.f}, theme, a);
    drawFitted(ren, style.small, lookName(),
               {m_preview.x + 12.f, m_preview.bottom() - 42.f, m_preview.width - 24.f, 34.f}, 0.86f, primary, true);

    if (m_topLabel.width > 0.f)
        drawFitted(ren, style.small, m_bars ? tr("palette.create", "Create a color") : m_request.look->name, m_topLabel,
                   0.78f, secondary, false);
    if (m_colorLabel.width > 0.f)
        drawFitted(ren, style.small, tr("palette.color", "Color"), m_colorLabel, 0.78f, secondary, false);
    if (m_mineLabel.width > 0.f) drawFitted(ren, style.small, tr("palette.mine", "My colors"), {m_mineLabel.x, m_mineLabel.y, m_mineLabel.width - 140.f, m_mineLabel.height},
               0.78f, secondary, false);
    if (m_remove.width > 0.f) {
        ren.drawRoundedRect(m_remove, theme.panelBorder.withAlpha(0.22f * a), m_remove.height * 0.5f);
        drawFitted(ren, style.small, tr("palette.remove", "Remove"), m_remove.shrunk(6.f), 0.72f, primary, true);
    }
    for (const Cell& cell : m_cells) {
        const bool chosen = cell.value == m_request.value;
        switch (cell.kind) {
            case Kind::Art:
            case Kind::All: {
                const nxui::Rect& r = cell.rect;
                const bool art = cell.kind == Kind::Art;
                ren.drawRoundedRect(r, theme.panelBorder.withAlpha(0.22f * a), r.height * 0.5f);
                switchu::material::drawCentered(ren, style.icons, art ? 0xE3F4 : 0xE877, {r.x + 24.f, r.center().y}, primary, 22.f); // image, done_all
                drawFitted(ren, style.small, art ? artName() : tr(m_request.look->applyAllKey, "Apply to all"), {r.x + 42.f, r.y, r.width - 56.f, r.height}, 0.80f, primary, true);
                break;
            }
            case Kind::Shape: {
                if (cell.value == shape()) {
                    ren.drawRoundedRect(cell.rect, theme.cursorNormal.withAlpha(0.20f * a), 14.f);
                    ren.drawRoundedRectOutline(cell.rect, theme.cursorNormal.withAlpha(0.55f * a), 14.f, 2.5f);
                }
                m_request.look->draw(ren, cell.rect.shrunk(8.f), cell.value, m_request.value, a);
                break;
            }
            case Kind::Version: {
                const bool has = cell.value == shape();
                const float radius = cell.rect.height * 0.5f;
                ren.drawRoundedRect(cell.rect, (has ? theme.cursorNormal.withAlpha(0.22f * a)
                                                    : theme.panelBorder.withAlpha(0.18f * a)), radius);
                if (has) ren.drawRoundedRectOutline(cell.rect, theme.cursorNormal.withAlpha(0.55f * a), radius, 2.5f);
                for (const auto& [version, name] : m_request.look->versions[static_cast<std::size_t>(familyOf(cell.value))])
                    if (version == cell.value)
                        drawFitted(ren, style.small, name, {cell.rect.x + 10.f, cell.rect.y, cell.rect.width - 20.f, cell.rect.height},
                                   0.74f, primary, true);
                break;
            }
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
                const float ink = m_request.look || canAdd() ? 0.9f : 0.3f;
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
