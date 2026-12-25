#include "SettingItemWidgets.hpp"
#include "widgets/ActionButton.hpp"
#include "widgets/LoadingCube.hpp"
#include "widgets/MaterialIcon.hpp"

#include <nxui/core/Renderer.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace settings::widgets {

namespace {

constexpr size_t kFitCacheLimit = 512;

std::unordered_map<std::string, std::string> g_fitCache;

std::string fitCacheKey(nxui::Font* font, const std::string& text, float scale, float maxWidth) {
    return std::to_string((std::uintptr_t)font)
         + "\n" + std::to_string(font ? font->revision() : 0)
         + "\n" + std::to_string((int)std::lround(maxWidth * 4.f))
         + "\n" + std::to_string((int)std::lround(scale * 1000.f))
         + "\n" + text;
}

void popCodepoint(std::string& s) {
    while (!s.empty()) {
        const unsigned char c = (unsigned char)s.back();
        s.pop_back();
        if ((c & 0xC0) != 0x80)
            break;
    }
}

std::string fitTextToWidthUncached(nxui::Font* font, const std::string& text,
                                   float scale, float maxWidth) {
    if (font->measure(text).x * scale <= maxWidth)
        return text;

    constexpr const char* kEllipsis = "...";
    std::string out = text;
    while (!out.empty()) {
        popCodepoint(out); // remove one codepoint at a time
        std::string candidate = out + kEllipsis;
        if (font->measure(candidate).x * scale <= maxWidth)
            return candidate;
    }
    return kEllipsis;
}

} // namespace

int tileFace(switchu::widgets::WidgetSize size) {
    return switchu::widgets::isLandscapeWideGameTile(size) ? 1
         : switchu::widgets::isTallPosterGameTile(size) ? 2 : 0;
}

void drawTileSizeChips(nxui::Renderer& ren, const nxui::Rect& area,
                       const std::vector<switchu::widgets::WidgetSize>& sizes, int hovered, int current,
                       bool focused, const nxui::Theme& theme, nxui::Font* font, float opacity,
                       std::vector<nxui::Rect>& chips) {
    auto& i18n = nxui::I18n::instance();
    static const char* const kGroupKeys[] = {"game.tile_square", "game.tile_wide", "game.tile_tall"};
    static const char* const kGroupNames[] = {"Square", "Wide", "Tall"};
    constexpr float kChipH = 36.f, kChipGap = 6.f, kGroupGap = 18.f;
    // Each group as wide as its chips or its name; the chips narrow until the
    // whole row fits the panel (eleven sizes at full width do not).
    int groupCount[3]{};
    for (const auto size : sizes)
        ++groupCount[tileFace(size)];
    float labelW[3]{};
    for (int g = 0; g < 3; ++g)
        if (groupCount[g] > 0)
            labelW[g] = font->measure(i18n.tr(kGroupKeys[g], kGroupNames[g])).x * 0.66f;
    const auto groupWidth = [&](int g, float w) {
        return std::max(groupCount[g] * w + (groupCount[g] - 1) * kChipGap, labelW[g]);
    };
    const float room = area.width - 48.f;
    float chipW = 58.f;
    for (; chipW > 36.f; chipW -= 2.f) { // ponytail: 36 px still holds "3x4"
        float total = -kGroupGap;
        for (int g = 0; g < 3; ++g)
            if (groupCount[g] > 0) total += groupWidth(g, chipW) + kGroupGap;
        if (total <= room) break;
    }
    const auto accent = theme.cursorNormal;
    const int shown = focused ? hovered : current >= 0 ? current : hovered;
    float x = area.x + 24.f, groupEnd = x;
    int lastFace = -1;
    chips.assign(sizes.size(), {});
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        const auto size = sizes[i];
        const int group = tileFace(size);
        if (group != lastFace) {
            if (lastFace >= 0) x = groupEnd + kGroupGap;
            groupEnd = x + groupWidth(group, chipW);
            const bool lit = shown >= 0 && shown < static_cast<int>(sizes.size())
                && group == tileFace(sizes[static_cast<std::size_t>(shown)]);
            ren.drawText(i18n.tr(kGroupKeys[group], kGroupNames[group]), {x, area.y + 16.f}, font,
                         (lit ? accent : theme.textSecondary).withAlpha(opacity), 0.66f);
            lastFace = group;
        }
        const nxui::Rect chip{x, area.y + 40.f, chipW, kChipH};
        chips[i] = chip;
        const bool here = static_cast<int>(i) == hovered;
        const bool lit = here && focused;
        ren.drawRoundedRect(chip, (lit ? accent : theme.panelBorder)
                                      .withAlpha((lit ? 0.95f : 0.22f) * opacity), 12.f);
        // Chosen while the ring is elsewhere (its style, the list).
        if (here && !focused && static_cast<int>(i) != current)
            ren.drawRoundedRectOutline(chip, accent.withAlpha(0.8f * opacity), 12.f, 1.5f);
        if (static_cast<int>(i) == current && !lit)
            ren.drawRoundedRect({chip.x + chip.width * 0.5f - 3.f, chip.bottom() - 7.f, 6.f, 3.f},
                                accent.withAlpha(opacity), 1.5f);
        const std::string label = std::to_string(size.columns) + "x" + std::to_string(size.rows);
        const auto measured = font->measure(label);
        ren.drawText(label, {chip.x + (chip.width - measured.x * 0.8f) * 0.5f,
                             chip.y + (chip.height - measured.y * 0.8f) * 0.5f},
                     font, (lit ? nxui::Color::white() : theme.textPrimary).withAlpha(opacity), 0.8f);
        x += chipW + kChipGap;
    }
}

std::string fitTextToWidth(nxui::Font* font, const std::string& text, float scale, float maxWidth) {
    if (!font || text.empty() || maxWidth <= 4.f)
        return {};

    std::string key = fitCacheKey(font, text, scale, maxWidth);
    auto cached = g_fitCache.find(key);
    if (cached != g_fitCache.end())
        return cached->second;

    std::string result = fitTextToWidthUncached(font, text, scale, maxWidth);
    if (g_fitCache.size() >= kFitCacheLimit)
        g_fitCache.clear();
    g_fitCache.emplace(std::move(key), result);
    return result;
}

namespace {

// Settings secondary copy — keep at/above the prior scale; wrap at most two lines.
constexpr float kDescScale = 0.78f;
constexpr float kDescLineSpacing = 1.15f;

// Word wrap (same rules as nxui::Label::wrappedLines), cached: rows are drawn
// every frame now, so the measuring must not be.
std::vector<std::string> wrapLinesUncached(nxui::Font* font, const std::string& text,
                                           float scale, float width) {
    std::vector<std::string> lines;
    auto w = [&](const std::string& s) { return font->measure(s).x * scale; };
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string para = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        std::string current;
        size_t i = 0;
        while (i < para.size()) {
            while (i < para.size() && para[i] == ' ') ++i;
            if (i >= para.size()) break;
            size_t wordEnd = i;
            while (wordEnd < para.size() && para[wordEnd] != ' ') ++wordEnd;
            std::string word = para.substr(i, wordEnd - i);
            std::string candidate = current.empty() ? word : current + " " + word;
            if (w(candidate) <= width) {
                current = std::move(candidate);
            } else {
                if (!current.empty()) { lines.push_back(current); current.clear(); }
                if (w(word) <= width) {
                    current = std::move(word);
                } else { // break an over-long word by bytes, like Label does
                    std::string chunk;
                    for (char ch : word) {
                        if (!chunk.empty() && w(chunk + ch) > width) { lines.push_back(chunk); chunk.clear(); }
                        chunk.push_back(ch);
                    }
                    current = std::move(chunk);
                }
            }
            i = wordEnd;
        }
        lines.push_back(current); // empty paragraph keeps its blank line
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return lines;
}

std::unordered_map<std::string, std::vector<std::string>> g_wrapCache;

std::vector<std::string> wrapLines(nxui::Font* font, const std::string& text, float scale, float width) {
    if (!font || text.empty())
        return {};
    std::string key = fitCacheKey(font, text, scale, width);
    auto it = g_wrapCache.find(key);
    if (it != g_wrapCache.end())
        return it->second;
    auto lines = wrapLinesUncached(font, text, scale, std::max(1.f, width));
    if (g_wrapCache.size() >= kFitCacheLimit)
        g_wrapCache.clear();
    g_wrapCache.emplace(std::move(key), lines);
    return lines;
}

std::string fitTextToTwoLinesUncached(nxui::Font* font, const std::string& text, float maxWidth) {
    if (wrapLinesUncached(font, text, kDescScale, maxWidth).size() <= 2)
        return text;

    constexpr const char* kEllipsis = "...";
    std::string out = text;
    while (!out.empty()) {
        popCodepoint(out);
        if (wrapLinesUncached(font, out + kEllipsis, kDescScale, maxWidth).size() <= 2)
            return out + kEllipsis;
    }
    return kEllipsis;
}

std::string fitTextToTwoLines(nxui::Font* font, const std::string& text, float maxWidth) {
    if (!font || text.empty() || maxWidth <= 4.f)
        return {};

    std::string key = fitCacheKey(font, text, kDescScale, maxWidth) + "\n2L";
    auto cached = g_fitCache.find(key);
    if (cached != g_fitCache.end())
        return cached->second;

    std::string result = fitTextToTwoLinesUncached(font, text, maxWidth);
    if (g_fitCache.size() >= kFitCacheLimit)
        g_fitCache.clear();
    g_fitCache.emplace(std::move(key), result);
    return result;
}

static void renderSideBySide(nxui::Renderer& ren, const SettingsScreen::SettingItem& m_item,
                          nxui::Font* labelFont,
                          nxui::Font* valueFont,
                          const nxui::Rect& r,
                          const nxui::Color& labelCol,
                          const nxui::Color& valueCol,
                          const nxui::Color& hair,
                          const nxui::Color& barTrack,
                          const nxui::Color& barFill) {
        struct Section {
            size_t header = 0;
            size_t firstValue = 0;
            size_t valueCount = 0;
        };
        std::vector<Section> sections;
        sections.reserve(4);
        for (size_t i = 0; i < m_item.deckEntries.size(); ++i) {
            if (m_item.deckEntries[i].header) {
                sections.push_back({i, i + 1, 0});
                continue;
            }
            if (!sections.empty())
                ++sections.back().valueCount;
        }
        if (sections.empty())
            return;

        constexpr float kColGap = 22.f;
        constexpr float kHeaderH = 30.f;
        constexpr float kRowH = 30.f;
        constexpr float kGapY = 8.f;
        const int n = (int)sections.size();
        const float colW = std::max(80.f, (r.width - kColGap * (float)(n - 1)) / (float)n);

        for (int s = 0; s < n; ++s) {
            const Section& sec = sections[(size_t)s];
            const auto& header = m_item.deckEntries[sec.header];
            const float x = r.x + (float)s * (colW + kColGap);
            float y = r.y;

            if (s > 0) {
                ren.drawRect({x - kColGap * 0.5f - 0.5f, r.y + 4.f, 1.f, r.height - 8.f}, hair);
            }

            constexpr float kHeaderScale = 0.78f;
            const std::string title = fitTextToWidth(labelFont, header.label, kHeaderScale, colW);
            ren.drawText(title, {x, y + 2.f}, labelFont, valueCol, kHeaderScale);
            y += kHeaderH;

            if (header.progress >= 0.f) {
                const float p = std::clamp(header.progress, 0.f, 1.f);
                const nxui::Rect track = {x, y, colW, 5.f};
                ren.drawRoundedRect(track, barTrack, 2.5f);
                ren.drawRoundedRect({track.x, track.y, track.width * p, track.height},
                                   barFill, 2.5f);
                y += 10.f;
            }
            y += kGapY;

            constexpr float kLabelScale = 0.66f;
            constexpr float kValueScale = 0.76f;
            for (size_t v = 0; v < sec.valueCount; ++v) {
                const auto& entry = m_item.deckEntries[sec.firstValue + v];
                const std::string label = fitTextToWidth(labelFont, entry.label, kLabelScale, colW * 0.48f);
                const std::string value = fitTextToWidth(valueFont, entry.value, kValueScale, colW * 0.52f);
                const float valueW = valueFont->measure(value).x * kValueScale;
                const float rowMid = y + kRowH * 0.5f;
                const float labelH = labelFont->measure(label).y * kLabelScale;
                const float valueH = valueFont->measure(value).y * kValueScale;
                ren.drawText(label,
                             {x, rowMid - labelH * 0.5f},
                             labelFont, labelCol, kLabelScale);
                ren.drawText(value,
                             {x + colW - valueW, rowMid - valueH * 0.5f},
                             valueFont, valueCol, kValueScale);
                y += kRowH;
            }
        }
    }

static void drawInfoDeck(nxui::Renderer& ren, const SettingsScreen::SettingItem& m_item,
                  const nxui::Rect& r, const SettingWidgetContext& ctx, float op) {
        nxui::Font* labelFont = ctx.smallFont;
        nxui::Font* valueFont = ctx.font ? ctx.font : labelFont;
        const nxui::Theme* theme = ctx.theme;
        if (!labelFont || !theme || m_item.deckEntries.empty())
            return;

        const nxui::Color labelCol = theme->textSecondary.withAlpha(theme->textSecondary.a * op);
        const nxui::Color valueCol = theme->textPrimary.withAlpha(0.96f * op);
        const nxui::Color hair = theme->panelBorder.withAlpha(
            (theme->mode == nxui::ThemeMode::Dark ? 0.16f : 0.12f) * op);
        const nxui::Color barTrack = theme->panelBorder.withAlpha(0.18f * op);
        const nxui::Color barFill = theme->cursorNormal.withAlpha(0.72f * op);

        if (m_item.deckSideBySide) {
            renderSideBySide(ren, m_item, labelFont, valueFont, r, labelCol, valueCol, hair, barTrack, barFill);
            return;
        }

        const int cols = std::clamp(m_item.deckColumns, 1, 4);
        constexpr float kGapX = 16.f;
        constexpr float kGapY = 8.f;
        constexpr float kCellH = 44.f;
        constexpr float kHeaderH = 30.f;
        const float cellW = std::max(36.f, (r.width - kGapX * (float)(cols - 1)) / (float)cols);

        float y = r.y;
        int col = 0;
        auto flushRowGap = [&]() {
            if (col > 0) {
                y += kCellH + kGapY;
                col = 0;
            }
        };

        for (size_t i = 0; i < m_item.deckEntries.size(); ++i) {
            const auto& entry = m_item.deckEntries[i];
            if (entry.header) {
                flushRowGap();
                constexpr float kHeaderScale = 0.78f;
                const std::string title = fitTextToWidth(labelFont, entry.label, kHeaderScale, r.width);
                ren.drawText(title, {r.x, y + 2.f}, labelFont, valueCol, kHeaderScale);
                y += kHeaderH;
                if (entry.progress >= 0.f) {
                    const float p = std::clamp(entry.progress, 0.f, 1.f);
                    const nxui::Rect track = {r.x, y, r.width, 5.f};
                    ren.drawRoundedRect(track, barTrack, 2.5f);
                    ren.drawRoundedRect({track.x, track.y, track.width * p, track.height},
                                       barFill, 2.5f);
                    y += 10.f;
                }
                y += kGapY;
                continue;
            }

            const nxui::Rect cell = {
                r.x + (float)col * (cellW + kGapX),
                y,
                cellW,
                kCellH
            };
            if (col > 0) {
                ren.drawRect({cell.x - kGapX * 0.5f - 0.5f, cell.y + 6.f, 1.f, cell.height - 12.f},
                             hair);
            }

            constexpr float kLabelScale = 0.68f;
            constexpr float kValueScale = 0.78f;
            const std::string label = fitTextToWidth(labelFont, entry.label, kLabelScale, cell.width);
            const std::string value = fitTextToWidth(valueFont, entry.value, kValueScale, cell.width);
            const float labelH = labelFont->measure(label).y * kLabelScale;
            const float valueH = valueFont->measure(value).y * kValueScale;
            const float stackH = labelH + 2.f + valueH;
            const float ty = cell.y + std::max(0.f, (cell.height - stackH) * 0.5f);
            ren.drawText(label, {cell.x, ty}, labelFont, labelCol, kLabelScale);
            ren.drawText(value, {cell.x, ty + labelH + 2.f}, valueFont, valueCol, kValueScale);

            ++col;
            if (col >= cols)
                flushRowGap();
        }
    }

// ── Immediate-mode primitives ────────────────────────────────────────────────

std::string trText(const std::string& s) {
    // Labels used to translate their text; keep that for keys stored in items.
    return s.empty() ? s : nxui::I18n::instance().tr(s, s);
}

// Same body as nxui::GlassBox::onRender (base, inner glow, highlight, rim).
void drawGlass(nxui::Renderer& ren, const nxui::Rect& r, float radius,
               const nxui::Color& base, float op,
               const nxui::Color& highlight = {1.f, 1.f, 1.f, 0.08f},
               const nxui::Color& border = {0.50f, 0.50f, 0.65f, 0.34f},
               float borderW = 0.f) {
    if (op <= 0.f || r.width <= 0.f || r.height <= 0.f)
        return;
    radius = std::max(0.f, radius);
    if (base.a * op > 0.002f) {
        ren.drawRoundedRect(r, base.withAlpha(base.a * op), radius);
        ren.drawRoundedRect(r.shrunk(1.f), base.withAlpha(base.a * 0.25f * op),
                            std::max(0.f, radius - 1.f));
    }
    if (highlight.a > 0.01f)
        ren.drawRoundedRectOutline(r.shrunk(1.f), highlight.withAlpha(highlight.a * 0.45f * op),
                                   std::max(0.f, radius - 1.f), 1.f);
    if (borderW > 0.f && border.a * op > 0.002f)
        ren.drawRoundedRectOutline(r, border.withAlpha(border.a * op), radius, borderW);
}

enum class HA { Left, Center, Right };

// Single line in a box, vertically centred (Label VAlign::Center).
void drawLine(nxui::Renderer& ren, nxui::Font* font, const std::string& text, float scale,
              const nxui::Rect& box, HA h, const nxui::Color& color, float op) {
    if (!font || text.empty() || op <= 0.01f)
        return;
    const nxui::Vec2 sz = font->measure(text);
    const float w = sz.x * scale, hgt = sz.y * scale;
    float x = box.x;
    if (h == HA::Center) x = box.x + (box.width - w) * 0.5f;
    else if (h == HA::Right) x = box.x + box.width - w;
    ren.drawText(text, {x, box.y + (box.height - hgt) * 0.5f}, font, color.withAlpha(op), scale);
}

// Top-left multiline block (Label multiline, VAlign::Top).
void drawLines(nxui::Renderer& ren, nxui::Font* font, const std::vector<std::string>& lines,
               float scale, float lineSpacing, nxui::Vec2 pos, const nxui::Color& color, float op) {
    if (!font || op <= 0.01f)
        return;
    const float step = font->measure("Ag").y * scale * std::max(0.1f, lineSpacing);
    for (const auto& line : lines) {
        if (!line.empty())
            ren.drawText(line, pos, font, color.withAlpha(op), scale);
        pos.y += step;
    }
}

float linesHeight(nxui::Font* font, size_t count, float scale, float lineSpacing) {
    if (!font || count == 0)
        return 0.f;
    const float lineH = font->measure("Ag").y * scale;
    return lineH + lineH * std::max(0.1f, lineSpacing) * (float)(count - 1);
}

// ── Rows ─────────────────────────────────────────────────────────────────────

using Item = SettingsScreen::SettingItem;
using IT = SettingsScreen::ItemType;

constexpr float kHorizontalInset = 14.f;
constexpr float kColumnGap = 12.f;
constexpr float kLabelGap = 6.f;
constexpr float kTextPadY = 6.f;
constexpr float kIndentStep = 28.f;
constexpr float kThumbW = kIndentStep * 3.f - kColumnGap; // its text starts at the third indent
constexpr float kThumbH = 56.f;
constexpr float kLabelLineSpacing = 1.15f;

constexpr float kGlyphButton = 56.f, kButtonGap = 8.f;

float preferredRightWidth(const Item& item, float rowWidth) {
    if (item.secondaryGlyph) return 2.f * kGlyphButton + kButtonGap;
    if (item.thumb || item.picture || item.indentLevel >= 3) { // the picture takes room from the text
        if (item.type == IT::Action) return 184.f;
        if (item.type == IT::Toggle) return 72.f;
    }
    switch (item.type) {
        case IT::Info:     return item.infoText.empty() ? 0.f : std::max(120.f, rowWidth * 0.42f);
        case IT::Toggle:   return item.isChecks() ? 0.f : std::max(120.f, rowWidth * 0.42f);
        case IT::Slider:
        case IT::Progress: return std::max(170.f, rowWidth * 0.42f);
        case IT::Selector: return std::max(170.f, rowWidth * 0.38f);
        case IT::Action:
            return item.secondaryButtonLabel.empty() ? std::max(160.f, rowWidth * 0.42f)
                                                     : std::max(220.f, rowWidth * 0.48f);
        default:           return 0.f;
    }
}

void drawToggle(nxui::Renderer& ren, const Item& item, const nxui::Rect& rr,
                const nxui::Theme* theme, float contentOp) {
    if (!theme)
        return;
    const float t = std::clamp(item.anim01, 0.f, 1.f);
    const nxui::Color offC(0.45f, 0.45f, 0.5f, 1.f);
    const nxui::Color bg = nxui::Color::lerp(offC, theme->cursorNormal, t).withAlpha(1.f);
    const nxui::Rect track = {rr.right() - 64.f, rr.y + (rr.height - 32.f) * 0.5f, 64.f, 32.f};
    drawGlass(ren, track, 16.f, bg, contentOp);
    const float travel = 64.f - 8.f - 24.f;
    drawGlass(ren, {track.x + 4.f + travel * t, track.y + 4.f, 24.f, 24.f}, 12.f,
              nxui::Color::white(), contentOp);
}

// One chip per box: [check] icon label. The focused one is item.primaryHit,
// where the overlay puts its cursor.
void drawChecks(nxui::Renderer& ren, Item& item, const nxui::Rect& rr,
                const SettingWidgetContext& ctx, float op) {
    const nxui::Theme* theme = ctx.theme;
    if (!theme)
        return;
    const int n = static_cast<int>(item.checkGlyphs.size());
    const bool cards = static_cast<bool>(item.drawCard);
    constexpr float kGap = 8.f, kBox = 22.f, kLineH = 46.f;
    const int columns = item.columnsOfChecks(), lines = item.linesOfChecks();
    const float lineStep = (rr.height + (cards ? 0.f : kGap)) / static_cast<float>(lines);
    const float kH = cards ? lineStep - 8.f : kLineH;
    const float w = (rr.width - kGap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    item.checkHits.resize(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const int line = i / columns, ofLine = std::min(columns, n - line * columns); // a short one, centred
        const float left = static_cast<float>(columns - ofLine) * 0.5f + static_cast<float>(i % columns);
        const nxui::Rect chip = {rr.x + left * (w + kGap),
                                 rr.y + (static_cast<float>(line) + 0.5f) * lineStep - kH * 0.5f
                                     - (cards ? 0.f : kGap * 0.5f), w, kH};
        item.checkHits[static_cast<std::size_t>(i)] = chip;
        if (item.contentFocused && item.actionButtonFocus == i)
            item.primaryHit = chip;
        const bool on = (item.intVal >> i) & 1;
        drawGlass(ren, chip, 12.f, nxui::Color(1.f, 1.f, 1.f, on ? 0.14f : 0.05f), op);
        // The box and its label: the whole chip, or the foot of a card.
        const nxui::Rect foot = {chip.x, chip.bottom() - kLineH, w, kLineH};
        const nxui::Rect box = {chip.x + 10.f, foot.y + (kLineH - kBox) * 0.5f, kBox, kBox};
        const float round = cards ? kBox * 0.5f : 6.f;
        if (cards) {
            if (on)
                ren.drawRoundedRectOutline(chip, theme->cursorNormal.withAlpha(0.8f * op), 12.f, 2.f);
            item.drawCard(ren, {chip.x + 10.f, chip.y + 10.f, w - 20.f, kH - kLineH - 10.f}, i, on,
                          *theme, op);
        }
        if (on) {
            ren.drawRoundedRect(box, theme->cursorNormal.withAlpha(op), round);
            switchu::material::drawCentered(ren, ctx.iconFont, 0xE5CA, box.center(),
                                            nxui::Color::white().withAlpha(op), 18.f);
        } else {
            ren.drawRoundedRectOutline(box, theme->textSecondary.withAlpha(op), round, 2.f);
        }
        const nxui::Color ink = on ? theme->textPrimary : theme->textSecondary;
        if (!cards)
            switchu::material::drawCentered(ren, ctx.iconFont, item.checkGlyphs[static_cast<std::size_t>(i)],
                                            {box.right() + 18.f, foot.y + kLineH * 0.5f}, ink.withAlpha(op), 22.f);
        const float textX = box.right() + (cards ? 10.f : 34.f);
        const nxui::Rect text = {textX, foot.y, std::max(0.f, chip.right() - 8.f - textX), kLineH};
        if (static_cast<std::size_t>(i) < item.options.size())
            drawLine(ren, ctx.smallFont,
                     fitTextToWidth(ctx.smallFont, trText(item.options[static_cast<std::size_t>(i)]), 0.72f, text.width),
                     0.72f, text, HA::Left, ink, op);
    }
}

void drawBar(nxui::Renderer& ren, const nxui::Rect& track, float fillW, float fillH,
             const nxui::Theme* theme, float op) {
    drawGlass(ren, track, 6.f, nxui::Color(0.3f, 0.3f, 0.35f, 0.5f), op);
    if (theme && fillW > 0.f)
        drawGlass(ren, {track.x, track.y + (track.height - fillH) * 0.5f, fillW, fillH}, 4.f,
                  theme->cursorNormal.withAlpha(0.9f), op);
}

void drawSlider(nxui::Renderer& ren, const Item& item, const nxui::Rect& rr,
                const SettingWidgetContext& ctx, float op) {
    constexpr float kKnobW = 18.f, kFillH = 10.f, kValueScale = 0.84f, kGap = 10.f;
    const float t = std::clamp(item.anim01, 0.f, 1.f);
    const std::string pctText = item.infoText.empty()
        ? std::to_string((int)std::round(t * 100.f)) + "%"
        : trText(item.infoText);

    // Size the value column to the label ("100%" or "190 wpm") so long
    // suffixes never paint over the track.
    float pctW = 44.f;
    if (ctx.smallFont && !pctText.empty())
        pctW = std::max(44.f, ctx.smallFont->measure(pctText).x * kValueScale + 2.f);
    pctW = std::min(pctW, std::max(44.f, rr.width * 0.45f));
    const float trackW = std::clamp(rr.width - pctW - kGap, 80.f, 260.f);
    const float fillW = (trackW - kKnobW) * t;
    const nxui::Rect pctRect = {rr.right() - pctW, rr.y, pctW, rr.height};
    const nxui::Rect track = {pctRect.x - kGap - trackW, rr.y + (rr.height - 14.f) * 0.5f, trackW, 14.f};

    drawBar(ren, track, fillW, kFillH, ctx.theme, op);
    drawGlass(ren, {track.x + fillW, track.y + (track.height - kKnobW) * 0.5f, kKnobW, kKnobW},
              kKnobW * 0.5f, nxui::Color::white(), op);
    if (ctx.theme)
        drawLine(ren, ctx.smallFont, pctText, kValueScale, pctRect, HA::Right, ctx.theme->textPrimary, op);
}

void drawSpinner(nxui::Renderer& ren, const nxui::Rect& r, const SettingWidgetContext& ctx, float op) {
    const nxui::Color accent = ctx.theme ? ctx.theme->cursorNormal : nxui::Color::white();
    const nxui::Color trail = ctx.theme ? ctx.theme->textSecondary : nxui::Color(0.8f, 0.8f, 0.8f, 1.f);
    constexpr float kTwoPi = 6.28318530718f;
    const float base = std::fmod(ctx.time * 5.4f, kTwoPi);
    const nxui::Vec2 center = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    const float outerRadius = std::max(6.f, std::min(r.width, r.height) * 0.5f - 1.5f);
    const float innerRadius = outerRadius * 0.42f;
    constexpr int kSpokes = 10;
    for (int i = 0; i < kSpokes; ++i) {
        const float angle = base + kTwoPi / (float)kSpokes * (float)i;
        const float weight = 1.f - ((float)i / (float)kSpokes);
        const nxui::Color spoke = nxui::Color::lerp(trail, accent, weight)
            .withAlpha((0.16f + 0.72f * weight) * op);
        ren.drawLine({center.x + std::cos(angle) * innerRadius, center.y + std::sin(angle) * innerRadius},
                     {center.x + std::cos(angle) * outerRadius, center.y + std::sin(angle) * outerRadius},
                     spoke, 2.2f - 0.9f * ((float)i / (float)kSpokes));
    }
    ren.drawCircle(center, std::max(1.8f, innerRadius * 0.16f), accent.withAlpha(0.30f * op), 18);
}

void drawProgress(nxui::Renderer& ren, const Item& item, const nxui::Rect& rr,
                  const SettingWidgetContext& ctx, float op) {
    if (item.floatVal < 0.f) { // indeterminate
        drawSpinner(ren, {rr.right() - 26.f, rr.y + (rr.height - 26.f) * 0.5f, 26.f, 26.f}, ctx, op);
        return;
    }
    const float t = std::clamp(item.floatVal, 0.f, 1.f);
    constexpr float pctW = 44.f;
    const float trackW = std::clamp(rr.width - pctW - 10.f, 110.f, 260.f);
    const nxui::Rect pctRect = {rr.right() - pctW, rr.y, pctW, rr.height};
    const nxui::Rect track = {pctRect.x - 10.f - trackW, rr.y + (rr.height - 12.f) * 0.5f, trackW, 12.f};
    drawBar(ren, track, trackW * t, track.height, ctx.theme, op);
    if (ctx.theme)
        drawLine(ren, ctx.smallFont, std::to_string((int)std::round(t * 100.f)) + "%", 0.78f,
                 pctRect, HA::Right, ctx.theme->textPrimary, op);
}

void drawSelector(nxui::Renderer& ren, const Item& item, const nxui::Rect& rr, float rowH,
                  const SettingWidgetContext& ctx, float op) {
    const int idx = std::clamp(item.intVal, 0, std::max(0, (int)item.options.size() - 1));
    const float w = std::max(170.f, rr.width);
    const float h = std::max(36.f, rowH - 22.f);
    const nxui::Rect pill = {rr.right() - w, rr.y + (rr.height - h) * 0.5f, w, h};
    if (!ctx.theme)
        return;
    drawGlass(ren, pill, 11.f, ctx.theme->panelBase.withAlpha(0.42f), op,
              {1.f, 1.f, 1.f, 0.08f}, ctx.theme->panelBorder.withAlpha(0.5f), 1.f);
    const std::string text = item.options.empty() ? std::string() : trText(item.options[idx]);
    const nxui::Rect box = {pill.x + 12.f, pill.y, std::max(0.f, pill.width - 24.f), pill.height};
    drawLine(ren, ctx.smallFont, fitTextToWidth(ctx.smallFont, text, 0.82f, box.width), 0.82f,
             box, HA::Left, ctx.theme->textPrimary, op);
}

void drawAction(nxui::Renderer& ren, Item& item, const nxui::Rect& rr, const nxui::Rect& row,
                const SettingWidgetContext& ctx, float alpha) {
    const bool glyphs = item.secondaryGlyph != 0;
    const bool hasSecondary = glyphs || !item.secondaryButtonLabel.empty();
    const float btnH = std::clamp(row.height - 16.f, 30.f, glyphs ? 60.f : row.height);
    float primaryW = std::max(120.f, std::min(rr.width * (hasSecondary ? 0.58f : 1.f), row.width * 0.28f));
    float secondaryW = hasSecondary ? std::max(48.f, std::min(64.f, rr.width * 0.22f)) : 0.f;
    if (glyphs) primaryW = secondaryW = kGlyphButton;
    const float totalW = primaryW + (hasSecondary ? secondaryW + kButtonGap : 0.f);
    if (totalW > rr.width) {
        const float s = rr.width / std::max(1.f, totalW);
        primaryW *= s;
        secondaryW *= s;
    }

    // Select on the left, × on the right of the pair.
    const nxui::Rect secondaryRect = {rr.right() - secondaryW, rr.y + (rr.height - btnH) * 0.5f, secondaryW, btnH};
    const nxui::Rect primaryRect = {
        hasSecondary ? secondaryRect.x - kButtonGap - primaryW : rr.right() - primaryW,
        rr.y + (rr.height - btnH) * 0.5f, primaryW, btnH};

    // Single-button rows keep the full-row focus treatment (card + cursor).
    // Dual-button rows light only the focused Select/× control.
    const bool primaryFocused = item.hasSecondaryAction() && item.contentFocused && item.actionButtonFocus == 0;
    const bool secondaryFocused = hasSecondary && item.contentFocused && item.actionButtonFocus == 1;
    const nxui::Color textCol = ctx.theme ? ctx.theme->textPrimary : nxui::Color::white();

    ActionButton::drawChrome(ren, primaryRect, 9.f, ctx.theme, alpha,
                             primaryFocused ? 1.f : 0.f, 1.f, item.destructive);
    float inset = 0.f;
    if (const nxui::Color color = item.swatch ? item.swatch() : nxui::Color(0.f, 0.f, 0.f, 0.f); color.a > 0.f) {
        const nxui::Rect swatch{primaryRect.x + 12.f, primaryRect.center().y - 13.f, 26.f, 26.f};
        ColorPalette::drawSwatch(ren, swatch, color, false, ctx.theme, alpha);
        inset = 34.f;
    }
    const nxui::Rect textBox{primaryRect.x + 10.f + inset, primaryRect.y + 4.f,
                             std::max(0.f, primaryRect.width - 20.f - inset), std::max(0.f, primaryRect.height - 8.f)};
    if (glyphs)
        switchu::material::drawCentered(ren, ctx.iconFont, item.buttonGlyph, primaryRect.center(), textCol.withAlpha(alpha), 24.f);
    else drawLine(ren, ctx.smallFont,
             item.swatch ? fitTextToWidth(ctx.smallFont, trText(item.buttonLabel), 0.84f, textBox.width)
                         : trText(item.effectiveButtonLabel()),
             0.84f, textBox, HA::Center, textCol, alpha);
    item.primaryHit = primaryRect;

    if (hasSecondary) {
        const bool can = !glyphs || item.hasSecondaryAction();
        ActionButton::drawChrome(ren, secondaryRect, 9.f, ctx.theme, can ? alpha : alpha * 0.45f,
                                 secondaryFocused ? 1.f : 0.f, 1.f, false);
        if (glyphs)
            switchu::material::drawCentered(ren, ctx.iconFont, item.secondaryGlyph, secondaryRect.center(),
                                            textCol.withAlpha(can ? alpha : alpha * 0.3f), 24.f);
        else drawLine(ren, ctx.smallFont, trText(item.secondaryButtonLabel), 0.90f,
                 {secondaryRect.x + 4.f, secondaryRect.y + 4.f, std::max(0.f, secondaryRect.width - 8.f),
                  std::max(0.f, secondaryRect.height - 8.f)},
                 HA::Center, textCol, alpha);
        item.secondaryHit = secondaryRect;
    } else {
        item.secondaryHit = {};
    }
}

// The whole picture, whatever its shape, or an empty frame.
void drawThumb(nxui::Renderer& ren, const Item& item, const nxui::Rect& slot,
               const SettingWidgetContext& ctx, float op) {
    const nxui::Texture* tex = item.thumb();
    if (tex && tex->valid() && tex->width() > 0 && tex->height() > 0) {
        const float k = std::min(slot.width / tex->width(), slot.height / tex->height());
        const float w = tex->width() * k, h = tex->height() * k;
        ren.drawTextureRounded(tex, {slot.center().x - w * 0.5f, slot.center().y - h * 0.5f, w, h},
                               6.f, nxui::Color::white().withAlpha(op));
        return;
    }
    if (!ctx.theme) return;
    ren.drawRoundedRect(slot, ctx.theme->panelBorder.withAlpha(0.16f * op), 8.f);
    if (!item.hasSecondaryAction()) // nothing to clear: the game has none
        switchu::material::drawCentered(ren, ctx.iconFont, 0xE3F4, slot.center(), // image
                                        ctx.theme->textSecondary.withAlpha(0.55f * op), 24.f);
}

// Label / description / preview on the left, the type's control on the right.
void drawRow(nxui::Renderer& ren, Item& item, const nxui::Rect& row,
             const SettingWidgetContext& ctx, float op) {
    const bool isSection = item.type == IT::Section;
    const float contentOp = op * (item.enabled ? 1.f : 0.42f);
    const float indent = std::max(0, item.indentLevel) * kIndentStep;
    const bool pictured = item.thumb || item.picture;
    const float thumbW = pictured ? kThumbW + kColumnGap : 0.f;
    const float innerX = row.x + kHorizontalInset + indent + thumbW;
    const float innerW = std::max(0.f, row.width - kHorizontalInset * 2.f - indent - thumbW);
    if (item.thumb) {
        const float h = std::min(kThumbH, row.height - 4.f);
        drawThumb(ren, item, {innerX - thumbW, row.y + (row.height - h) * 0.5f, kThumbW, h}, ctx, contentOp);
    } else if (item.picture) {
        item.picture(ren, {innerX - thumbW, row.y + 6.f, kThumbW, row.height - 12.f}, contentOp);
    }

    float rightW = std::clamp(preferredRightWidth(item, row.width), 0.f, innerW);
    // Inline sample before the control: [label] [12:34] [dropdown]
    const bool showPreview = item.previewFont && !item.previewText.empty();
    if (showPreview && rightW > 0.f)
        rightW = std::min(rightW, 178.f);
    const std::string previewText = showPreview ? trText(item.previewText) : std::string();
    const float previewW = showPreview
        ? std::clamp(item.previewFont->measure(previewText).x + 8.f, 88.f, 140.f) : 0.f;

    float usedTrailing = 0.f;
    if (previewW > 0.f) usedTrailing += previewW;
    if (rightW > 0.f) usedTrailing += rightW;
    if (previewW > 0.f && rightW > 0.f) usedTrailing += kColumnGap;
    if (usedTrailing > 0.f) usedTrailing += kColumnGap;

    const float leftW = std::max(0.f, innerW - usedTrailing);
    float cursorX = innerX + leftW + (usedTrailing > 0.f ? kColumnGap : 0.f);
    const nxui::Rect previewRect = {cursorX, row.y, previewW, row.height};
    if (previewW > 0.f)
        cursorX += previewW + kColumnGap;
    // Checkboxes and previews go in a strip under the text (extraHeight).
    const float textRowH = row.height - (item.isChecks() || item.drawExtra ? item.extraHeight : 0.f);
    const nxui::Rect rightRect = {cursorX, row.y, rightW, textRowH};

    // Text stack: title (optionally wrapped) + up to two lines of description.
    nxui::Font* font = ctx.font;
    nxui::Font* small = ctx.smallFont;
    const float labelScale = isSection ? 0.82f : 0.94f;
    std::string label = trText(item.label);
    if (pictured) label = fitTextToWidth(font, label, labelScale, leftW);
    std::vector<std::string> labelLines;
    float labelH = 0.f;
    if (font && !label.empty()) {
        if (item.wrapLabel) {
            labelLines = wrapLines(font, label, labelScale, std::max(1.f, leftW));
            labelH = linesHeight(font, labelLines.size(), labelScale, kLabelLineSpacing);
        } else {
            labelLines.push_back(label);
            labelH = font->measure(label).y * labelScale;
        }
    }
    const bool showDesc = !item.description.empty() && !isSection && small;
    std::vector<std::string> descLines;
    float descH = 0.f;
    if (showDesc) {
        const std::string desc = fitTextToTwoLines(small, trText(item.description), leftW);
        if (!desc.empty()) {
            descLines = wrapLines(small, desc, kDescScale, std::max(1.f, leftW));
            descH = linesHeight(small, descLines.size(), kDescScale, kDescLineSpacing);
        }
    }

    const float totalTextH = labelH + (showDesc ? kLabelGap + descH : 0.f);
    // Keep a little air above/below the title+subtitle stack inside the row.
    const float vPad = showDesc ? kTextPadY : 0.f;
    const float textTop = row.y + vPad + std::max(0.f, (textRowH - vPad * 2.f - totalTextH) * 0.5f);

    const nxui::Theme* theme = ctx.theme;
    const nxui::Color labelCol = !theme ? nxui::Color::white()
        : ((isSection || !item.enabled) ? theme->textSecondary : theme->textPrimary);
    drawLines(ren, font, labelLines, labelScale, kLabelLineSpacing, {innerX, textTop}, labelCol, contentOp);
    if (showDesc) {
        // Alert red for performance / risk notes (e.g. High hero quality).
        const nxui::Color descCol = item.descriptionAlert ? nxui::Color(0.95f, 0.34f, 0.32f, 1.f)
            : (theme ? theme->textSecondary : nxui::Color::white());
        drawLines(ren, small, descLines, kDescScale, kDescLineSpacing,
                  {innerX, textTop + labelH + kLabelGap}, descCol, contentOp);
    }
    if (showPreview)
        drawLine(ren, item.previewFont, previewText, 1.f, previewRect, HA::Right,
                 theme ? theme->textPrimary : nxui::Color::white(), contentOp);

    switch (item.type) {
        case IT::Info:
            if (theme && rightW > 0.f)
                drawLine(ren, small, fitTextToWidth(small, trText(item.infoText), 0.84f, rightRect.width),
                         0.84f, rightRect, HA::Right, theme->textSecondary, op);
            break;
        case IT::Toggle:
            if (item.isChecks())
                drawChecks(ren, item, {innerX, row.y + textRowH - 6.f, innerW, item.extraHeight}, ctx, contentOp);
            else drawToggle(ren, item, rightRect, theme, contentOp);
            break;
        case IT::Slider:   drawSlider(ren, item, rightRect, ctx, op); break;
        case IT::Progress: drawProgress(ren, item, rightRect, ctx, op); break;
        case IT::Selector: drawSelector(ren, item, rightRect, textRowH, ctx, op); break;
        case IT::Action:   drawAction(ren, item, rightRect, row, ctx, contentOp); break;
        default: break;
    }
    if (item.drawExtra && theme)
        item.drawExtra(ren, {innerX, row.y + textRowH, innerW, item.extraHeight - 6.f}, *theme, contentOp);
}

// Same tumble cube as Theme Shop / Icon Shop catalog loading.
void drawLoadingPanel(nxui::Renderer& ren, const Item& item, const nxui::Rect& r,
                      const SettingWidgetContext& ctx, float op) {
    const nxui::Color accent = ctx.theme ? ctx.theme->cursorNormal : nxui::Color::white();
    const nxui::Color text = ctx.theme ? ctx.theme->textPrimary : nxui::Color::white();
    constexpr float kCube = 112.f, kCaptionGap = 28.f, kCaptionScale = 0.88f;
    const std::string caption = trText(!item.infoText.empty() ? item.infoText : item.label);
    nxui::Vec2 cap = {0.f, 0.f};
    if (ctx.font && !caption.empty()) {
        cap = ctx.font->measure(caption);
        cap.x *= kCaptionScale;
        cap.y *= kCaptionScale;
    }
    const float stackH = kCube + (cap.y > 0.f ? kCaptionGap + cap.y : 0.f);
    const float stackTop = r.y + std::max(0.f, (r.height - stackH) * 0.5f);
    const nxui::Vec2 center = {r.x + r.width * 0.5f, stackTop + kCube * 0.5f};
    switchu::ui::drawLoadingCube(ren, center, kCube, ctx.time, accent, op);
    if (cap.y > 0.f)
        ren.drawText(caption, {center.x - cap.x * 0.5f, stackTop + kCube + kCaptionGap},
                     ctx.font, text.withAlpha(op), kCaptionScale);
}

} // namespace

void drawSettingItem(nxui::Renderer& ren, SettingsScreen::SettingItem& item,
                     const nxui::Rect& card, const SettingWidgetContext& ctx,
                     float opacity, bool selected) {
    if (opacity <= 0.01f || card.width <= 0.f || card.height <= 0.f)
        return;
    const bool isSection = item.type == IT::Section;
    const bool isDeck = item.type == IT::InfoDeck;
    const bool isLoading = item.type == IT::Loading;

    // List rows: no outline, focus wash only when selected. Info deck: recessed
    // well vs the content sheet. Sections / loading: invisible.
    if (const nxui::Theme* theme = ctx.theme) {
        const bool dark = theme->mode == nxui::ThemeMode::Dark;
        if (isDeck) {
            const nxui::Color well = nxui::Color::lerp(
                theme->panelBase,
                dark ? nxui::Color::black() : nxui::Color(0.52f, 0.55f, 0.62f, 1.f),
                dark ? 0.24f : 0.20f);
            drawGlass(ren, card, 18.f, well.withAlpha(dark ? 0.80f : 0.84f), opacity,
                      theme->panelHighlight.withAlpha(dark ? 0.08f : 0.22f),
                      theme->panelBorder.withAlpha(dark ? 0.24f : 0.16f), 1.f);
        } else if (!isLoading && selected) {
            drawGlass(ren, card, isSection ? 14.f : 12.f,
                      theme->panelBase.withAlpha(dark ? 0.42f : 0.50f), opacity,
                      theme->panelHighlight.withAlpha(0.06f));
        }
    }

    const float insetX = isSection ? 6.f : (isDeck ? 18.f : (isLoading ? 0.f : 10.f));
    const float insetY = isSection ? 4.f : (isDeck ? 16.f : (isLoading ? 0.f : 4.f));
    const nxui::Rect r = {card.x + insetX, card.y + insetY,
                          std::max(0.f, card.width - insetX * 2.f),
                          std::max(0.f, card.height - insetY * 2.f)};
    switch (item.type) {
        case IT::InfoDeck: drawInfoDeck(ren, item, r, ctx, opacity); break;
        case IT::Loading:  drawLoadingPanel(ren, item, r, ctx, opacity); break;
        default:           drawRow(ren, item, r, ctx, opacity); break;
    }
}

} // namespace settings::widgets
