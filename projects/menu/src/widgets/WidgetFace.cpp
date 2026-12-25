#include "WidgetFace.hpp"

#include "BatteryDrawing.hpp"
#include "QuickSettingsOverlay.hpp"
#include "settings/SettingItemWidgets.hpp"
#include <nxui/core/Font.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/SolidContour.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace switchu::widgets {
namespace {

using nxui::Color;
using nxui::Rect;
using nxui::Vec2;

constexpr float kPi = 3.14159265f;
constexpr float kTau = 6.28318531f;
constexpr float kUnit = 146.f; // a 1x1 card on the 5x3 grid: every measure is for it

const Color kPaper(0.94f, 0.93f, 0.90f, 1.f);
const Color kVinyl(0.06f, 0.06f, 0.07f, 1.f);
const Color kAlarm(1.f, 0.32f, 0.28f, 1.f);
const Color kHalf(1.f, 0.72f, 0.20f, 1.f);
const Color kFine(0.18f, 0.80f, 0.45f, 1.f);

std::string tr(const char* key, const char* fallback) {
    return nxui::I18n::instance().tr(key, fallback);
}

// One item of a comma-separated translation.
std::string listItem(const std::string& list, int index) {
    std::size_t start = 0;
    for (; index > 0; --index) {
        start = list.find(',', start);
        if (start == std::string::npos) return {};
        ++start;
    }
    return list.substr(start, list.find(',', start) - start);
}

// A date in the language's own order: "%d" the day, "%m" the month's name, "%y" the year.
// A month inside a date may be written differently (24 de diciembre, 24 декабря).
std::string writtenDate(std::string text, const char* months, int year, int month, int day) {
    const auto put = [&](const char* what, const std::string& value) {
        if (const auto at = text.find(what); at != std::string::npos) text.replace(at, 2, value);
    };
    put("%d", std::to_string(day));
    put("%y", std::to_string(year));
    put("%m", listItem(tr(months, "January,February,March,April,May,June,July,"
                          "August,September,October,November,December"), std::clamp(month, 0, 11)));
    return text;
}

bool valid(const nxui::Texture* texture) { return texture && texture->valid(); }

float aspectOf(const nxui::Texture* texture, float otherwise) {
    if (!valid(texture)) return otherwise;
    return static_cast<float>(texture->width()) /
        std::max(1.f, static_cast<float>(texture->height()));
}

// The part of a picture that covers `area`, zoomed in on a point of it.
Rect coverPart(const nxui::Texture& texture, const Rect& area, float zoom = 1.f,
               float focusX = 0.5f, float focusY = 0.5f) {
    const float w = static_cast<float>(texture.width()), h = static_cast<float>(texture.height());
    const float target = area.width / std::max(1.f, area.height);
    float partW = w, partH = h;
    if (w / std::max(1.f, h) > target) partW = h * target;
    else partH = w / target;
    partW /= std::max(1.f, zoom);
    partH /= std::max(1.f, zoom);
    return {(w - partW) * focusX, (h - partH) * focusY, partW, partH};
}

Rect containIn(const Rect& area, float aspect) {
    Rect r = area;
    if (aspect > area.width / std::max(1.f, area.height)) {
        r.height = area.width / aspect;
        r.y += (area.height - r.height) * 0.5f;
    } else {
        r.width = area.height * aspect;
        r.x += (area.width - r.width) * 0.5f;
    }
    return r;
}

enum class Align { Left, Center, Right };

// Everything a face needs at hand. Sizes are written for a 146 px cell and
// multiplied by k, so a face is the same picture at any size.
struct Pen {
    nxui::Renderer& ren;
    const WidgetFace& face;
    const FaceLive& live;
    Rect card;
    float radius;
    float k;
    float a;

    float px(float v) const { return v * k; }
    Color ink(float alpha = 0.96f) const {
        return face.light ? Color(0.11f, 0.13f, 0.18f, alpha * a) : Color(1.f, 1.f, 1.f, alpha * a);
    }
    Color soft() const { return ink(0.68f); }
    Color white(float alpha = 0.96f) const { return Color(1.f, 1.f, 1.f, alpha * a); }
    Color black(float alpha) const { return Color(0.f, 0.f, 0.f, alpha * a); }
    Color accent(float alpha = 1.f) const { return face.accent.withAlpha(alpha * a); }
    Color fade(const Color& c, float alpha = 1.f) const { return c.withAlpha(c.a * alpha * a); }
    // Readable on the accent.
    Color onAccent() const {
        const auto& c = face.accent;
        return c.r * 0.299f + c.g * 0.587f + c.b * 0.114f > 0.62f
            ? Color(0.10f, 0.12f, 0.16f, 0.96f * a) : white();
    }
    Rect inside(float margin) const { return card.shrunk(px(margin)); }

    void background() const { ren.drawRoundedRect(card, accent(0.13f), radius); }

    nxui::Font* fontFor(float size) const {
        return live.big && live.big->ptSize() > 0 && px(size) > 34.f ? live.big : live.font;
    }
    float scaleFor(float size) const { return px(size) / (fontFor(size) == live.big ? 96.f : 24.f); }
    float height(const std::string& text, float size) const {
        const auto* font = fontFor(size);
        return font ? font->measure(text).y * scaleFor(size) : 0.f;
    }
    // A line of text in `area`, centred in its height: shrunk a little when it
    // is long, then cut with "...".
    void line(const std::string& text, const Rect& area, float size, const Color& color,
              Align align = Align::Left) const {
        nxui::Font* font = fontFor(size);
        if (!font || text.empty() || area.width <= 4.f) return;
        float scale = scaleFor(size);
        Vec2 measured = font->measure(text);
        const std::string* shown = &text;
        std::string cut;
        if (measured.x * scale > area.width) {
            scale = std::max(scale * 0.72f, area.width / measured.x);
            if (measured.x * scale > area.width + 0.5f) {
                // Rounded: the focus zoom must not measure it anew each frame.
                scale = std::max(0.05f, std::round(scale * 50.f) / 50.f);
                cut = settings::widgets::fitTextToWidth(font, text, scale, std::floor(area.width));
                shown = &cut;
                measured = font->measure(cut);
            }
        }
        const float width = measured.x * scale;
        const float x = align == Align::Left ? area.x
            : align == Align::Center ? area.x + (area.width - width) * 0.5f
                                     : area.right() - width;
        ren.drawText(*shown, {x, area.y + (area.height - measured.y * scale) * 0.5f},
                     font, color, scale);
    }
    void icon(std::uint32_t glyph, const Vec2& center, float size, const Color& color) const {
        if (!live.icons) return;
        char text[4]{static_cast<char>(0xE0 | (glyph >> 12)),
                     static_cast<char>(0x80 | ((glyph >> 6) & 0x3F)),
                     static_cast<char>(0x80 | (glyph & 0x3F)), 0};
        const float scale = px(size) / 24.f;
        const Vec2 measured = live.icons->measure(text);
        ren.drawText(text, {center.x - measured.x * scale * 0.5f, center.y - measured.y * scale * 0.5f},
                     live.icons, color, scale);
    }
    // The small title every card has, at the same place. Returns its foot.
    float header(const std::string& text) const { return header(text, soft()); }
    float header(const std::string& text, const Color& color) const {
        const Rect area{card.x + px(12.f), card.y + px(8.f), card.width - px(24.f), px(20.f)};
        line(text, area, 14.f, color);
        return area.bottom();
    }
    void picture(const nxui::Texture* texture, const Rect& area, float corner) const {
        if (valid(texture))
            ren.drawTextureSubRounded(texture, coverPart(*texture, area), area, corner, white(1.f));
        else
            ren.drawRoundedRect(area, ink(0.10f), corner);
    }
    void bar(const Rect& track, float progress, const Color& color) const {
        ren.drawRoundedRect(track, ink(0.16f), track.height * 0.5f);
        const float filled = track.width * std::clamp(progress, 0.f, 1.f);
        if (filled > 0.5f)
            ren.drawRoundedRect({track.x, track.y, std::max(filled, track.height), track.height},
                                color, track.height * 0.5f);
    }
    void ring(const Vec2& c, float r, float thickness, float progress, const Color& color) const {
        constexpr int kSegments = 64;
        const auto at = [&](float t) {
            const float angle = -kPi * 0.5f + kTau * t;
            return Vec2{c.x + std::cos(angle) * r, c.y + std::sin(angle) * r};
        };
        for (int i = 0; i < kSegments; ++i)
            ren.drawLine(at(static_cast<float>(i) / kSegments),
                         at(static_cast<float>(i + 1) / kSegments), ink(0.16f), thickness);
        progress = std::clamp(progress, 0.f, 1.f);
        if (progress <= 0.f) return;
        const int steps = std::max(1, static_cast<int>(std::ceil(progress * kSegments)));
        for (int i = 0; i < steps; ++i)
            ren.drawLine(at(progress * static_cast<float>(i) / static_cast<float>(steps)),
                         at(progress * static_cast<float>(i + 1) / static_cast<float>(steps)),
                         color, thickness);
        ren.drawCircle(at(0.f), thickness * 0.5f, color, 16);
        ren.drawCircle(at(progress), thickness * 0.5f, color, 16);
    }
    void ellipse(const Vec2& c, float rx, float ry, const Color& color) const {
        constexpr int kSegments = 40;
        for (int i = 0; i < kSegments; ++i) {
            const float t0 = kTau * static_cast<float>(i) / kSegments;
            const float t1 = kTau * static_cast<float>(i + 1) / kSegments;
            ren.drawTriangle(c, {c.x + std::cos(t0) * rx, c.y + std::sin(t0) * ry},
                             {c.x + std::cos(t1) * rx, c.y + std::sin(t1) * ry}, color);
        }
    }
    void spectrum(const Rect& area, const Color& color, float low, float high) const {
        if (!live.bars || live.barCount <= 0) return;
        const float step = area.width / static_cast<float>(live.barCount);
        const float width = step * 0.6f;
        for (int i = 0; i < live.barCount; ++i) {
            const float level = live.bars[i];
            const float h = px(2.f) + (area.height - px(2.f)) * level;
            ren.drawRoundedRect({area.x + step * (static_cast<float>(i) + 0.2f),
                                 area.bottom() - h, width, h},
                                color.withAlpha((low + (high - low) * level) * a), width * 0.5f);
        }
    }
};

// ── Clock and calendar ──

std::string clockText(int hour, int minute) {
    char text[8];
    std::snprintf(text, sizeof(text), "%02d:%02d", hour % 24, minute % 60);
    return text;
}

void drawDial(const Pen& p, const Vec2& c, float r, bool numerals) {
    p.ren.drawCircle(c, r, p.ink(0.07f), 72);
    p.ren.drawRoundedRectOutline({c.x - r, c.y - r, r * 2.f, r * 2.f}, p.ink(0.30f), r,
                                 std::max(1.5f, r * 0.03f));
    const auto at = [&](float turn, float distance) { // turn 0 at twelve
        const float angle = turn * kTau - kPi * 0.5f;
        return Vec2{c.x + std::cos(angle) * r * distance, c.y + std::sin(angle) * r * distance};
    };
    for (int i = 0; i < 12; ++i) {
        const bool quarter = i % 3 == 0;
        if (quarter && numerals) {
            const Vec2 n = at(static_cast<float>(i) / 12.f, 0.80f);
            const float side = p.px(30.f);
            p.line(std::to_string(i == 0 ? 12 : i), {n.x - side, n.y - side * 0.5f, side * 2.f, side},
                   22.f, p.ink(0.86f), Align::Center);
        } else {
            p.ren.drawLine(at(static_cast<float>(i) / 12.f, quarter ? 0.78f : 0.85f),
                           at(static_cast<float>(i) / 12.f, 0.92f),
                           p.ink(quarter ? 0.80f : 0.42f), std::max(1.5f, r * (quarter ? 0.05f : 0.03f)));
        }
    }
    const float minute = static_cast<float>(p.live.now.tm_min) + static_cast<float>(p.live.now.tm_sec) / 60.f;
    const float hour = static_cast<float>(p.live.now.tm_hour % 12) + minute / 60.f;
    const auto hand = [&](float turn, float length, float width, const Color& color) {
        const Vec2 tip = at(turn, length), tail = at(turn + 0.5f, 0.12f);
        p.ren.drawLine(tail, tip, color, width);
        p.ren.drawCircle(tip, width * 0.5f, color, 12);
        p.ren.drawCircle(tail, width * 0.5f, color, 12);
    };
    hand(hour / 12.f, 0.50f, std::max(2.5f, r * 0.085f), p.ink());
    hand(minute / 60.f, 0.74f, std::max(2.f, r * 0.06f), p.ink());
    hand(static_cast<float>(p.live.now.tm_sec) / 60.f, 0.80f, std::max(1.f, r * 0.022f), p.accent());
    p.ren.drawCircle(c, std::max(2.5f, r * 0.07f), p.accent(), 24);
}

// Two cards; at the minute the new figures come down over the old ones.
void drawFlip(const Pen& p, const Rect& area, float size) {
    const auto& now = p.live.now;
    const float gap = p.px(6.f);
    const float width = (area.width - gap) * 0.5f;
    const float t = std::clamp(p.live.minuteAge / 0.45f, 0.f, 1.f);
    const float down = 1.f - (1.f - t) * (1.f - t) * (1.f - t);
    const int minute = now.tm_min, before = (minute + 59) % 60;
    const int hour = now.tm_hour, hourBefore = minute == 0 ? (hour + 23) % 24 : hour;
    const auto card = [&](float x, int value, int old) {
        const Rect r{x, area.y, width, area.height};
        const float corner = p.px(10.f);
        const Color top = p.face.light ? Color(1.f, 1.f, 1.f, 0.92f * p.a) : Color(0.17f, 0.18f, 0.21f, 0.96f * p.a);
        const Color low = p.face.light ? Color(0.90f, 0.91f, 0.94f, 0.92f * p.a) : Color(0.11f, 0.12f, 0.14f, 0.96f * p.a);
        p.ren.drawRoundedGradient(r, top, low, corner);
        char text[4];
        p.ren.pushClipRect(r);
        const float shift = value == old ? 0.f : (1.f - down) * r.height;
        std::snprintf(text, sizeof(text), "%02d", value);
        p.line(text, {r.x + p.px(4.f), r.y - shift, r.width - p.px(8.f), r.height}, size, p.ink(), Align::Center);
        if (shift > 0.f) {
            std::snprintf(text, sizeof(text), "%02d", old);
            p.line(text, {r.x + p.px(4.f), r.y + r.height - shift, r.width - p.px(8.f), r.height}, size,
                   p.ink(0.96f * (1.f - down)), Align::Center);
        }
        p.ren.popClipRect();
        p.ren.drawRect({r.x, r.y + r.height * 0.5f - p.px(0.75f), r.width, p.px(1.5f)},
                       p.face.light ? p.black(0.14f) : p.black(0.55f));
    };
    card(area.x, hour, hourBefore);
    card(area.x + width + gap, minute, before);
}

void drawClock(const Pen& p) {
    p.background();
    const auto& now = p.live.now;
    const Rect in = p.inside(12.f);
    const std::string day = weekdayName(now.tm_wday), date = dayAndMonth(now.tm_mon, now.tm_mday);
    const bool wide = in.width > in.height * 1.6f, large = p.face.rows > 1 || p.face.poster;
    const auto style = static_cast<ClockStyle>(p.face.style);
    // Its two lines of date, centred under or beside the time.
    const auto dateLines = [&](const Rect& area, float size) {
        const float h = p.px(size * 1.35f);
        const float top = area.y + (area.height - h * 2.f) * 0.5f;
        p.line(day, {area.x, top, area.width, h}, size, p.ink(0.86f), Align::Center);
        p.line(date, {area.x, top + h, area.width, h}, size * 0.88f, p.soft(), Align::Center);
    };

    if (style == ClockStyle::Analog) {
        if (wide) {
            const float r = in.height * 0.5f;
            drawDial(p, {in.x + r, in.y + r}, r, false);
            const Rect side{in.x + r * 2.f + p.px(12.f), in.y, in.width - r * 2.f - p.px(12.f), in.height};
            p.line(clockText(now.tm_hour, now.tm_min), {side.x, side.y + side.height * 0.10f, side.width, side.height * 0.42f},
                   36.f, p.ink(), Align::Center);
            dateLines({side.x, side.y + side.height * 0.54f, side.width, side.height * 0.36f}, 15.f);
        } else {
            const float r = std::min(in.width, in.height) * 0.5f;
            drawDial(p, {in.x + in.width * 0.5f, in.y + in.height * 0.5f}, r, large);
        }
        return;
    }
    if (style == ClockStyle::Flip) {
        const float h = wide ? in.height * 0.98f : large ? in.height * 0.56f : in.height * 0.62f;
        const float w = wide ? std::min(in.width, h * 2.1f) : in.width;
        const float foot = large ? p.px(56.f) : 0.f;
        drawFlip(p, {in.x + (in.width - w) * 0.5f, in.y + (in.height - h - foot) * 0.5f, w, h},
                 large ? 92.f : wide ? 72.f : 42.f);
        if (large) dateLines({in.x, in.bottom() - foot, in.width, foot}, 19.f);
        return;
    }
    const std::string time = clockText(now.tm_hour, now.tm_min);
    if (large) {
        p.line(time, {in.x, in.y + in.height * 0.16f, in.width, in.height * 0.42f}, 88.f, p.ink(), Align::Center);
        dateLines({in.x, in.y + in.height * 0.60f, in.width, in.height * 0.24f}, 20.f);
    } else if (wide) {
        p.line(time, {in.x, in.y + in.height * 0.06f, in.width, in.height * 0.58f}, 54.f, p.ink(), Align::Center);
        p.line(day + ", " + date, {in.x, in.y + in.height * 0.68f, in.width, in.height * 0.22f}, 16.f,
               p.soft(), Align::Center);
    } else {
        p.line(time, in, 34.f, p.ink(), Align::Center);
    }
}

void drawCalendar(const Pen& p) {
    p.background();
    const auto& now = p.live.now;
    const Rect card = p.card;
    const auto marked = [&](int year, int month, int day) { // month 0-11
        return std::find(p.live.dates.begin(), p.live.dates.end(),
                         year * 10000 + (month + 1) * 100 + day) != p.live.dates.end();
    };
    if (p.face.columns == 1) {
        p.line(weekdayName(now.tm_wday), {card.x + p.px(8.f), card.y + card.height * 0.10f, card.width - p.px(16.f), card.height * 0.24f},
               15.f, p.soft(), Align::Center);
        p.line(std::to_string(now.tm_mday),
               {card.x + p.px(8.f), card.y + card.height * 0.33f, card.width - p.px(16.f), card.height * 0.52f},
               54.f, p.ink(), Align::Center);
        if (marked(now.tm_year + 1900, now.tm_mon, now.tm_mday))
            p.ren.drawCircle({card.x + card.width * 0.5f, card.bottom() - p.px(14.f)}, p.px(3.5f), p.accent(), 16);
        return;
    }
    const std::string weekdays = tr("calendar.weekdays", "S,M,T,W,T,F,S");
    const int first = tr("calendar.first_weekday", "0") == "1" ? 1 : 0;
    const std::string title = writtenDate(tr("calendar.month_year", "%m %y"), "calendar.months",
                                          now.tm_year + 1900, now.tm_mon, 1);
    const float cellW = (card.width - p.px(16.f)) / 7.f;
    const auto figure = [&](const Rect& r, int day, bool today, bool mark, float size) {
        const Vec2 c{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
        const float round = std::min(r.width, r.height) * 0.48f;
        if (today) p.ren.drawCircle(c, round, p.accent(0.95f), 40);
        p.line(std::to_string(day), r, size, today ? p.onAccent() : p.ink(0.78f), Align::Center);
        if (mark)
            p.ren.drawCircle({c.x, c.y + round * 0.80f}, std::max(1.5f, round * 0.15f),
                             today ? p.onAccent() : p.accent(), 12);
    };

    if (p.face.rows == 1) { // this week
        p.line(title, {card.x + p.px(8.f), card.y + p.px(8.f), card.width - p.px(16.f), p.px(24.f)}, 16.f,
               p.ink(0.86f), Align::Center);
        const int today = (now.tm_wday - first + 7) % 7;
        const float top = card.y + p.px(40.f), foot = card.bottom() - p.px(12.f);
        for (int column = 0; column < 7; ++column) {
            std::tm day = now;
            day.tm_mday += column - today;
            day.tm_hour = 12; // away from any clock change
            day.tm_isdst = -1;
            std::mktime(&day);
            const float x = card.x + p.px(8.f) + cellW * static_cast<float>(column);
            p.line(listItem(weekdays, column), {x, top, cellW, p.px(22.f)}, 13.f, p.soft(), Align::Center);
            figure({x, top + p.px(24.f), cellW, foot - top - p.px(24.f)}, day.tm_mday, column == today,
                   marked(day.tm_year + 1900, day.tm_mon, day.tm_mday), 21.f);
        }
        return;
    }
    // A weekday row and up to six weeks.
    const float headerH = card.height * 0.14f;
    p.line(title, {card.x + p.px(8.f), card.y + p.px(6.f), card.width - p.px(16.f), headerH}, 17.f, p.ink(), Align::Center);
    const float top = card.y + p.px(6.f) + headerH;
    const float cellH = (card.bottom() - top - p.px(6.f)) / 7.f;
    const auto cell = [&](int column, int row) {
        return Rect{card.x + p.px(8.f) + static_cast<float>(column) * cellW,
                    top + static_cast<float>(row) * cellH, cellW, cellH};
    };
    for (int column = 0; column < 7; ++column)
        p.line(listItem(weekdays, column), cell(column, 0), 12.f, p.soft(), Align::Center);
    const int blanks = calendarLeadingBlanks(now.tm_mday, now.tm_wday, first);
    const int days = calendarDaysInMonth(now.tm_year + 1900, now.tm_mon + 1);
    for (int day = 1; day <= days; ++day)
        figure(cell((blanks + day - 1) % 7, (blanks + day - 1) / 7 + 1), day, day == now.tm_mday,
               marked(now.tm_year + 1900, now.tm_mon, day), 13.f);
}

// ── Batteries ──

// The tablet between its two Joy-Cons, each in its colour.
void drawConsole(const Pen& p, const Rect& bounds) {
    const auto& l = p.live;
    // The Joy-Con pictures are taller than the console's own rails.
    constexpr float kJoyHeight = 238.6f / 250.f;
    float bodyH = bounds.height;
    float joyW = bodyH * kJoyHeight * aspectOf(l.joyLeftTex, 194.f / 600.f);
    float bodyW = bodyH * aspectOf(l.consoleTex, 431.f / 250.f);
    float gap = std::max(1.6f, bodyH * 0.028f);
    const float width = joyW * 2.f + bodyW + 2.f * gap;
    if (const float fit = bounds.width / std::max(1.f, width); fit < 1.f) {
        bodyH *= fit; joyW *= fit; bodyW *= fit; gap *= fit;
    }
    const float joyH = bodyH * kJoyHeight;
    const Vec2 c = bounds.center();
    const float x = c.x - (joyW * 2.f + bodyW + 2.f * gap) * 0.5f;
    if (valid(l.joyLeftTex))
        p.ren.drawTexture(l.joyLeftTex, {x, c.y - joyH * 0.5f, joyW, joyH}, p.fade(l.railLeft));
    if (valid(l.consoleTex))
        p.ren.drawTexture(l.consoleTex, {x + joyW + gap, c.y - bodyH * 0.5f, bodyW, bodyH},
                          Color(0.06f, 0.06f, 0.07f, p.a));
    if (valid(l.joyRightTex))
        p.ren.drawTexture(l.joyRightTex, {x + joyW + bodyW + 2.f * gap, c.y - joyH * 0.5f, joyW, joyH},
                          p.fade(l.railRight));
}

// Each one is a battery itself, filled as far as it is charged: upwards, or to
// the right when it lies down.
void drawBatteryCell(const Pen& p, const Rect& cell, const ControllerBattery* pad, bool named) {
    const auto& l = p.live;
    const int percent = std::clamp(pad ? pad->percent : l.batteryPercent, 0, 100);
    const bool charging = pad ? pad->charging : l.batteryCharging;
    const Color level = percent < 15 ? kAlarm : percent < 40 ? kHalf : kFine;
    const bool lying = cell.width > cell.height * 1.35f;
    const bool alone = !lying && cell.width > p.px(200.f); // the console by itself, in the large one
    const float radius = std::min(p.px(18.f), std::min(cell.width, cell.height) * 0.22f), rim = p.px(4.f);
    p.ren.drawRoundedRect(cell, p.ink(0.08f), radius);
    const Rect well = cell.shrunk(rim);
    Rect fill = well;
    const float part = static_cast<float>(percent) / 100.f;
    if (lying) {
        fill.width = std::max(p.px(6.f), well.width * part);
    } else {
        fill.height = std::max(p.px(6.f), well.height * part);
        fill.y = well.bottom() - fill.height;
    }
    p.ren.drawRoundedRect(fill, p.fade(level, p.face.light ? 0.50f : 0.42f),
                          std::min(radius - rim, std::min(fill.width, fill.height) * 0.5f));
    p.ren.drawRoundedRectOutline(cell, p.fade(level, 0.75f), radius, std::max(1.5f, p.px(1.8f)));

    // Its picture and its figure: side by side lying down, else one over the other.
    const Rect in = cell.shrunk(p.px(9.f));
    const float nameH = named ? p.px(17.f) : 0.f;
    Rect art = in, text = in;
    if (lying) {
        art.width = in.width * 0.56f;
        text.x = art.right() + p.px(6.f);
        text.width = in.right() - text.x;
    } else {
        text.height = std::min(p.px(alone ? 60.f : 38.f), in.height * 0.34f) + nameH;
        text.y = in.bottom() - text.height;
        art.height = text.y - in.y - p.px(3.f);
    }
    std::string name = tr("widget.battery_console", "Console");
    if (!pad) {
        drawConsole(p, art.shrunk(p.px(2.f)));
    } else {
        const bool pro = pad->kind == BatteryDevice::Pro;
        const nxui::Texture* texture = pro ? l.proTex
            : pad->kind == BatteryDevice::JoyLeft ? l.joyLeftTex : l.joyRightTex;
        const Color tint = pad->hasColor ? pad->tint
            : pad->kind == BatteryDevice::JoyLeft ? l.railLeft
            : pad->kind == BatteryDevice::JoyRight ? l.railRight : p.ink();
        if (valid(texture)) {
            const Rect at = containIn(pro ? art.shrunk(p.px(4.f)) : art, aspectOf(texture, 1.f));
            // Its own shape behind, or a red one is lost on a red charge.
            p.ren.drawTexture(texture, at.expanded(p.px(2.f)), p.face.light ? p.white(0.9f) : p.black(0.45f));
            p.ren.drawTexture(texture, at, p.fade(tint));
        }
        name = pro ? "Pro " + pad->label : "Joy-Con " + pad->label;
    }
    Rect figureArea = text;
    figureArea.height -= nameH;
    if (lying && named) { // both lines, in the middle together
        figureArea.height = std::min(p.px(44.f), text.height - nameH);
        figureArea.y = text.y + (text.height - figureArea.height - nameH) * 0.5f;
    }
    const std::string figure = std::to_string(percent) + "%";
    const float size = std::min(alone ? 46.f : lying ? 34.f : 26.f, figureArea.width / p.k / (charging ? 2.9f : 2.3f));
    const float boltW = charging ? p.px(size * 0.42f) : 0.f, boltGap = charging ? p.px(4.f) : 0.f;
    const nxui::Font* font = p.fontFor(size);
    if (!font) return;
    // The figure and its bolt are centred as one.
    const float width = font->measure(figure).x * p.scaleFor(size);
    const float x = figureArea.x + (figureArea.width - width - boltW - boltGap) * 0.5f;
    p.line(figure, {x, figureArea.y, width + 1.f, figureArea.height}, size, p.ink());
    if (charging) {
        const float boltH = boltW * 1.7f;
        battery_drawing::drawLightningBolt(p.ren,
            {x + width + boltGap, figureArea.y + (figureArea.height - boltH) * 0.5f, boltW, boltH},
            Color(1.f, 0.80f, 0.16f, p.a), Color(1.f, 0.64f, 0.08f, 0.72f * p.a), std::max(0.8f, p.px(0.8f)));
    }
    if (named)
        p.line(name, {text.x, figureArea.bottom(), text.width, nameH}, 13.f, p.soft(), Align::Center);
}

void drawBatteries(const Pen& p) {
    p.background();
    const auto& pads = p.live.controllers;
    const bool large = p.face.rows > 1;
    const float gap = p.px(8.f);
    Rect in = p.inside(9.f);
    // The console, and as many controllers as fit, all alike.
    const int count = p.face.columns == 1 ? 0 : std::min(large ? 4 : 2, static_cast<int>(pads.size()));
    if (large && count > 0) { // the console lies over them
        Rect top = in;
        top.height = (in.height - gap) * 0.42f;
        drawBatteryCell(p, top, nullptr, true);
        in.y = top.bottom() + gap;
        in.height -= top.height + gap;
    }
    const int first = large && count > 0 ? 1 : 0, cells = count + 1 - first;
    const float width = (in.width - gap * static_cast<float>(cells - 1)) / static_cast<float>(cells);
    for (int i = 0; i < cells; ++i) {
        const int which = i + first;
        drawBatteryCell(p, {in.x + (width + gap) * static_cast<float>(i), in.y, width, in.height},
                        which == 0 ? nullptr : &pads[static_cast<std::size_t>(which - 1)], large);
    }
}

// ── The last game ──

// Its background and logo; without them its cover, enlarged behind itself.
void drawGameBanner(const Pen& p, const Rect& area, bool large) {
    const auto& l = p.live;
    const Color white = p.white();
    if (valid(l.gameHero)) {
        p.picture(l.gameHero, area, p.radius);
    } else if (valid(l.gameIcon)) {
        p.ren.drawTextureSubRounded(l.gameIcon, coverPart(*l.gameIcon, area, 1.25f), area, p.radius, p.white(1.f));
        p.ren.drawRoundedRect(area, p.black(0.38f), p.radius);
    } else {
        p.ren.drawRoundedRect(area, p.face.light ? p.black(0.45f) : p.accent(0.20f), p.radius);
    }
    // So the texts read over any picture.
    p.ren.drawRoundedGradient({area.x, area.y, area.width, area.height}, p.black(0.30f), p.black(0.55f), p.radius);
    const float pad = p.px(12.f);
    p.line(tr("widget.continue", "Keep playing"), {area.x + pad, area.y + p.px(8.f), area.width - pad * 2.f, p.px(20.f)},
           large ? 16.f : 14.f, p.white(0.92f));
    const float foot = area.bottom() - p.px(10.f), timeW = area.width * 0.30f;
    const float logoH = area.height * (large ? 0.36f : 0.40f);
    const Rect logo{area.x + pad, foot - logoH, area.width - pad * 3.f - timeW, logoH};
    p.line(l.gameTime, {area.right() - pad - timeW, foot - p.px(20.f), timeW, p.px(20.f)},
           large ? 17.f : 14.f, p.white(0.86f), Align::Right);
    if (valid(l.gameLogo)) {
        Rect r = containIn(logo, aspectOf(l.gameLogo, 1.f));
        r.x = logo.x;
        r.y = logo.bottom() - r.height;
        p.ren.drawTexture(l.gameLogo, r, white);
        return;
    }
    float x = logo.x;
    if (valid(l.gameIcon) && !valid(l.gameHero) && !large) { // its cover, whole
        p.picture(l.gameIcon, {x, foot - logoH, logoH, logoH}, p.px(8.f));
        x += logoH + p.px(8.f);
    }
    p.line(l.gameTitle.empty() ? tr("widget.no_recent_game", "No recent game") : l.gameTitle,
           {x, foot - p.px(large ? 28.f : 22.f), logo.right() - x, p.px(large ? 30.f : 24.f)},
           large ? 24.f : 18.f, white);
}

// Its cover, name and time on the plain card.
void drawGameCard(const Pen& p, const Rect& area) {
    const auto& l = p.live;
    p.line(tr("widget.continue", "Keep playing"),
           {area.x + p.px(12.f), area.y + p.px(8.f), area.width - p.px(24.f), p.px(20.f)}, 14.f, p.soft());
    const float top = area.y + p.px(32.f), h = area.bottom() - p.px(12.f) - top;
    const float side = std::min(h, area.width * 0.36f);
    const Rect icon{area.x + p.px(12.f), top + (h - side) * 0.5f, side, side};
    p.picture(l.gameIcon, icon, p.px(12.f));
    const float x = icon.right() + p.px(12.f), w = area.right() - p.px(12.f) - x;
    const float mid = icon.y + side * 0.5f;
    p.line(l.gameTitle.empty() ? tr("widget.no_recent_game", "No recent game") : l.gameTitle,
           {x, mid - p.px(25.f), w, p.px(26.f)}, 18.f, p.ink());
    p.line(l.gameTime, {x, mid + p.px(1.f), w, p.px(22.f)}, 15.f, p.soft());
}

void drawRecent(const Pen& p) {
    const auto& past = p.live.past;
    const bool card = static_cast<RecentStyle>(p.face.style) == RecentStyle::Card;
    const auto main = [&](const Rect& area, bool large) {
        if (card) drawGameCard(p, area);
        else drawGameBanner(p, area, large);
    };
    if (p.face.rows == 1 || past.empty()) {
        if (card) p.background();
        main(p.card, p.face.rows > 1);
        return;
    }
    p.background();
    const float gap = p.px(10.f);
    const int count = std::min<int>(3, static_cast<int>(past.size()));
    if (p.face.columns >= 4) { // beside it, by name
        const float width = p.card.width * 0.62f;
        main({p.card.x, p.card.y, width, p.card.height}, true);
        const Rect side{p.card.x + width + gap, p.card.y + gap, p.card.width - width - gap * 2.f, p.card.height - gap * 2.f};
        const float h = (side.height - gap * 2.f) / 3.f;
        const float top = side.y + (side.height - h * static_cast<float>(count) - gap * static_cast<float>(count - 1)) * 0.5f;
        for (int i = 0; i < count; ++i) {
            const Rect row{side.x, top + (h + gap) * static_cast<float>(i), side.width, h};
            p.picture(past[static_cast<std::size_t>(i)].icon, {row.x, row.y, h, h}, p.px(10.f));
            p.line(past[static_cast<std::size_t>(i)].title,
                   {row.x + h + gap, row.y, row.width - h - gap, h}, 16.f, p.ink());
        }
        return;
    }
    const float side = (p.card.width - gap * 4.f) / 3.f;
    const float mainH = p.card.height - side - gap * 2.f;
    main({p.card.x, p.card.y, p.card.width, mainH}, true);
    float x = p.card.x + (p.card.width - side * static_cast<float>(count) - gap * static_cast<float>(count - 1)) * 0.5f;
    for (int i = 0; i < count; ++i, x += side + gap)
        p.picture(past[static_cast<std::size_t>(i)].icon, {x, p.card.y + mainH + gap, side, side}, p.px(10.f));
}

// ── Music ──

// A record: black vinyl with the picture on its label, or in two colours like
// the lock screen's. The lamp's reflection stays put while it turns.
void drawRecord(const Pen& p, const Vec2& c, float r, float angle, const nxui::Texture* label,
                const Color* one = nullptr, const Color* two = nullptr) {
    const bool coloured = one && two;
    if (coloured) {
        constexpr int kSlices = 24;
        for (int i = 0; i < kSlices * 2; ++i) {
            const float t0 = angle + kPi * static_cast<float>(i) / kSlices, t1 = t0 + kPi / kSlices;
            const Color& side = i < kSlices ? *one : *two;
            p.ren.drawTriangle(c, {c.x + std::cos(t0) * r, c.y + std::sin(t0) * r},
                               {c.x + std::cos(t1) * r, c.y + std::sin(t1) * r},
                               Color(side.r * 0.85f, side.g * 0.85f, side.b * 0.85f, p.a));
        }
    } else {
        p.ren.drawCircle(c, r, p.fade(kVinyl), 72);
    }
    for (int ring = 0; ring < 5; ++ring) {
        const float q = r * (0.93f - 0.095f * static_cast<float>(ring));
        p.ren.drawRoundedRectOutline({c.x - q, c.y - q, q * 2.f, q * 2.f},
                                     coloured ? p.black(0.20f) : p.white(0.07f), q, std::max(1.f, p.px(1.f)));
    }
    for (const float lamp : {-2.25f, 0.89f}) {
        constexpr int kWedge = 6;
        constexpr float kSpread = 0.40f;
        for (int i = 0; i < kWedge; ++i) {
            const float t0 = lamp - kSpread + kSpread * 2.f * static_cast<float>(i) / kWedge;
            const float t1 = t0 + kSpread * 2.f / kWedge;
            const float edge = 1.f - std::fabs((static_cast<float>(i) + 0.5f) / kWedge - 0.5f) * 2.f;
            const Color light = p.white(0.12f * edge);
            const auto at = [&](float t, float q) {
                return Vec2{c.x + std::cos(t) * r * q, c.y + std::sin(t) * r * q};
            };
            p.ren.drawTriangle(at(t0, 0.40f), at(t0, 0.97f), at(t1, 0.97f), light);
            p.ren.drawTriangle(at(t0, 0.40f), at(t1, 0.97f), at(t1, 0.40f), light);
        }
    }
    p.ren.drawRoundedRectOutline({c.x - r, c.y - r, r * 2.f, r * 2.f}, p.white(0.14f), r, std::max(1.f, p.px(1.2f)));
    if (valid(label)) {
        p.ren.drawTextureCircle(label, c, r * 0.40f, angle, p.white(1.f));
    } else {
        p.ren.drawCircle(c, r * 0.36f, coloured ? p.fade(*one) : p.accent(), 40);
        p.ren.drawCircle(c, r * 0.31f, p.fade(kPaper), 40);
        // A mark on the label, so its turning shows.
        p.ren.drawCircle({c.x + std::cos(angle) * r * 0.20f, c.y + std::sin(angle) * r * 0.20f},
                         r * 0.05f, coloured ? p.fade(*two) : p.accent(), 16);
    }
    p.ren.drawCircle(c, r * 0.045f, p.fade(kVinyl), 16);
}

// The arm goes in as the song does; paused, it lifts and swings away.
void drawTurntable(const Pen& p, const Rect& area) {
    const float side = std::min(area.width, area.height);
    const Rect base{area.x + (area.width - side) * 0.5f, area.y + (area.height - side) * 0.5f, side, side};
    p.ren.drawRoundedGradient(base, p.face.light ? Color(0.97f, 0.97f, 0.98f, p.a) : Color(0.26f, 0.27f, 0.31f, p.a),
                              p.face.light ? Color(0.84f, 0.85f, 0.88f, p.a) : Color(0.16f, 0.17f, 0.20f, p.a), side * 0.09f);
    const float r = side * 0.415f;
    const Vec2 c{base.x + side * 0.455f, base.y + side * 0.525f};
    p.ren.drawCircle({c.x, c.y + side * 0.012f}, r + side * 0.022f, p.black(0.30f), 72);
    drawRecord(p, c, r, p.live.discAngle, p.live.songCover);

    const Vec2 pivot{base.x + side * 0.905f, base.y + side * 0.105f};
    const float length = side * 0.735f;
    const float dx = c.x - pivot.x, dy = c.y - pivot.y, apart = std::sqrt(dx * dx + dy * dy);
    const float progress = std::clamp(p.live.songProgress, 0.f, 1.f);
    // Where its needle sits this far from the centre (law of cosines).
    const auto angleAt = [&](float distance) {
        const float cosine = (apart * apart + length * length - distance * distance) / (2.f * apart * length);
        return std::atan2(dy, dx) - std::acos(std::clamp(cosine, -1.f, 1.f));
    };
    const float rest = kPi * 0.5f; // straight down, beside the record
    const float angle = rest + (angleAt(r * (0.92f - 0.44f * progress)) - rest) * p.live.arm;
    const float lift = (1.f - p.live.arm) * side * 0.012f;
    const Vec2 way{std::cos(angle), std::sin(angle)}, across{-way.y, way.x};
    const auto along = [&](float t, float off = 0.f) {
        return Vec2{pivot.x + way.x * length * t + across.x * off, pivot.y + way.y * length * t + across.y * off - lift};
    };
    const Color metal = Color(0.80f, 0.82f, 0.86f, p.a);
    p.ren.drawLine({pivot.x + side * 0.01f, pivot.y + side * 0.02f},
                   {along(0.98f).x + side * 0.012f, along(0.98f).y + side * 0.02f + lift * 2.f}, p.black(0.28f), side * 0.022f);
    p.ren.drawLine(along(-0.10f), along(0.96f), metal, side * 0.020f);
    p.ren.drawLine(along(-0.13f), along(-0.06f), Color(0.30f, 0.32f, 0.36f, p.a), side * 0.055f);
    p.ren.drawLine(along(0.88f), along(1.f), p.accent(), side * 0.045f);
    p.ren.drawCircle({pivot.x, pivot.y}, side * 0.058f, Color(0.45f, 0.47f, 0.52f, p.a), 32);
    p.ren.drawCircle({pivot.x, pivot.y}, side * 0.034f, metal, 24);
    // Its lamp: lit while it plays.
    p.ren.drawCircle({base.x + side * 0.075f, base.bottom() - side * 0.075f}, side * 0.018f,
                     p.live.songPlaying ? p.fade(kFine) : p.black(0.35f), 16);
}

// The sleeve with its record half out; it goes in as the song is paused.
void drawSleeve(const Pen& p, const Rect& area) {
    const float side = std::min(area.height, area.width / 1.40f);
    const float out = 0.62f + 0.38f * p.live.arm;
    const float whole = side * 1.40f;
    const Rect sleeve{area.x + (area.width - whole) * 0.5f, area.y + (area.height - side) * 0.5f, side, side};
    const float r = side * 0.47f;
    const Vec2 c{sleeve.x + side * 0.5f + side * 0.42f * out, sleeve.y + side * 0.5f};
    p.ren.drawCircle({c.x + p.px(2.f), c.y + p.px(3.f)}, r, p.black(0.30f), 72);
    drawRecord(p, c, r, p.live.discAngle, nullptr, &p.live.discOne, &p.live.discTwo);
    p.ren.drawRoundedRect({sleeve.x + p.px(3.f), sleeve.y + p.px(4.f), side, side}, p.black(0.32f), side * 0.05f);
    if (valid(p.live.songCover)) p.picture(p.live.songCover, sleeve, side * 0.045f);
    else p.ren.drawRoundedRect(sleeve, Color(0.17f, 0.18f, 0.20f, p.a), side * 0.045f);
}

// The light on a glass: a slanted band across `area`, its middle at `where` (0-1).
void drawSheen(const Pen& p, const Rect& area, float where, float strength) {
    constexpr int kStrips = 40;
    const float slant = area.height * 0.33f;
    const auto x = [&](float t, float by) { return std::clamp(area.x + area.width * t + by, area.x, area.right()); };
    for (int i = 0; i < kStrips; ++i) {
        const float from = static_cast<float>(i) / kStrips, to = from + 1.f / kStrips;
        const float off = ((from + to) * 0.5f - where) / 0.10f, light = strength * std::exp(-off * off);
        if (light < 0.004f) continue;
        const Vec2 a{x(from, slant), area.y}, b{x(to, slant), area.y};
        const Vec2 c{x(to, -slant), area.bottom()}, d{x(from, -slant), area.bottom()};
        p.ren.drawTriangle(a, b, c, p.white(light));
        p.ren.drawTriangle(a, c, d, p.white(light));
    }
}

// What the front of a cassette has: its label, with the window where the reels
// turn and the tape passes from one to the other with the song.
void drawCassetteLabel(const Pen& p, const Rect& body, bool named) {
    const float h = body.height, w = body.width;
    const Rect label{body.x + w * 0.065f, body.y + h * 0.075f, w * 0.87f, h * 0.66f};
    if (valid(p.live.songCover)) p.picture(p.live.songCover, label, h * 0.05f);
    else p.ren.drawRoundedGradient(label, p.fade(p.live.discOne), p.fade(p.live.discTwo), h * 0.05f);
    const Rect strip{label.x + w * 0.03f, label.y + h * 0.045f, label.width - w * 0.06f, h * 0.17f};
    p.ren.drawRoundedRect(strip, p.fade(kPaper), h * 0.025f);
    if (named)
        p.line(p.live.songTitle, {strip.x + w * 0.02f, strip.y, strip.width - w * 0.04f, strip.height},
               h * 0.105f / p.k, Color(0.15f, 0.16f, 0.20f, 0.92f * p.a), Align::Center);
    const Rect window{body.x + w * 0.17f, label.y + h * 0.265f, w * 0.66f, h * 0.335f};
    const float round = window.height * 0.5f;
    p.ren.drawRoundedRect(window, Color(0.09f, 0.09f, 0.11f, 0.94f * p.a), round);
    // The tape ends where the window does. (Clip rects are not turned in space.)
    const auto within = [&](Vec2 at) {
        const Vec2 end{std::clamp(at.x, window.x + round, window.right() - round), window.y + round};
        const Vec2 off = at - end;
        const float far = std::hypot(off.x, off.y);
        if (off.x != 0.f) return far > round ? end + off * (round / far) : at;
        return Vec2{at.x, std::clamp(at.y, window.y, window.bottom())};
    };
    const float progress = std::clamp(p.live.songProgress, 0.f, 1.f);
    for (int side = 0; side < 2; ++side) {
        const Vec2 c{window.x + window.width * (side == 0 ? 0.24f : 0.76f), window.y + round};
        const float full = side == 0 ? 1.f - progress : progress;
        // The tape's area is what passes, so its radius grows with the root.
        const float tape = h * std::sqrt(0.115f * 0.115f + (0.235f * 0.235f - 0.115f * 0.115f) * full);
        constexpr int kSlices = 48;
        const auto rim = [&](int i) {
            const float t = kTau * static_cast<float>(i) / kSlices;
            return within({c.x + std::cos(t) * tape, c.y + std::sin(t) * tape});
        };
        for (int i = 0; i < kSlices; ++i) p.ren.drawTriangle(c, rim(i), rim(i + 1), Color(0.36f, 0.24f, 0.18f, p.a));
        p.ren.drawCircle(c, h * 0.10f, p.fade(kPaper), 32);
        p.ren.drawCircle(c, h * 0.062f, Color(0.15f, 0.16f, 0.19f, p.a), 24);
        for (int tooth = 0; tooth < 6; ++tooth) {
            const float t = p.live.discAngle * 1.6f + kTau * static_cast<float>(tooth) / 6.f;
            p.ren.drawLine({c.x + std::cos(t) * h * 0.040f, c.y + std::sin(t) * h * 0.040f},
                           {c.x + std::cos(t) * h * 0.070f, c.y + std::sin(t) * h * 0.070f}, p.fade(kPaper), h * 0.022f);
        }
    }
}

void drawCassetteScrews(const Pen& p, const Rect& body) {
    for (const float x : {0.035f, 0.965f})
        for (const float y : {0.07f, 0.93f})
            p.ren.drawCircle({body.x + body.width * x, body.y + body.height * y}, body.height * 0.016f, p.white(0.26f), 12);
}

void drawCassetteHoles(const Pen& p, const Rect& body) {
    for (const float x : {0.30f, 0.43f, 0.57f, 0.70f})
        p.ren.drawCircle({body.x + body.width * x, body.y + body.height * 0.90f}, body.height * 0.026f, p.black(0.60f), 16);
}

constexpr float kCassetteShape = 1.55f, kCassetteThick = 0.15f, kCassetteFoot = 0.035f, kCassetteFootTop = 0.80f;

Vec2 cassetteAngles(const Vec2& lean) {
    return {lean.x + 0.26f * (1.f - std::min(1.f, std::fabs(lean.x))), lean.y * 0.8f + 0.18f};
}

void drawCassette(const Pen& p, const Rect& area, bool named) {
    const Rect body = containIn(area, kCassetteShape);
    const float h = body.height, w = body.width;
    p.ren.drawRoundedRect({body.x + h * 0.015f, body.y + h * 0.03f, w, h}, p.black(0.28f), h * 0.08f);
    p.ren.drawRoundedGradient(body, Color(0.25f, 0.26f, 0.30f, p.a), Color(0.15f, 0.16f, 0.19f, p.a), h * 0.08f);
    drawCassetteLabel(p, body, named);
    // The foot: a trapezium with its holes.
    const float footTop = body.y + h * 0.80f;
    const Vec2 a{body.x + w * 0.22f, footTop}, b{body.x + w * 0.78f, footTop};
    const Vec2 d{body.x + w * 0.17f, body.bottom()}, e{body.x + w * 0.83f, body.bottom()};
    const Color foot = p.white(0.09f);
    p.ren.drawTriangle(a, b, e, foot);
    p.ren.drawTriangle(a, e, d, foot);
    drawCassetteHoles(p, body);
    drawCassetteScrews(p, body);
}

// The same one in space, half turned: two shells with their seam, and the foot
// thicker than the rest. `s`: its height.
void drawCassette3d(const Pen& p, const Vec2& centre, float s, bool named) {
    using nxui::Silhouette;
    auto& ren = p.ren;
    const float w = s * kCassetteShape, corner = s * 0.07f, px = std::max(1.f, p.px(0.8f));
    const Rect body{centre.x - w * 0.5f, centre.y - s * 0.5f, w, s};
    const auto at = [&](float z) { ren.setTiltHeight(z * s); };
    const auto tone = [&](float v) { return Color(v, v * 1.03f, v * 1.18f, p.a); };
    constexpr float kThick = kCassetteThick, kFoot = kCassetteFoot;

    ren.beginTilt({centre, cassetteAngles(p.face.lean)});
    at(-kThick - 0.05f); // its shadow, on what is behind
    for (const float out : {0.06f, 0.04f, 0.02f, 0.f})
        ren.drawRoundedRect(Rect{body.x + s * 0.02f, body.y + s * 0.05f, w, s}.expanded(s * out), p.black(0.08f), corner + s * out);
    at(-kThick * 0.54f);
    ren.drawTiltSides({body, corner}, s * kThick * 0.46f, tone(0.17f));
    at(-kThick * 0.48f); // the seam
    ren.drawTiltSides({body.shrunk(s * 0.006f), corner}, s * kThick * 0.06f, tone(0.05f));
    at(0.f);
    ren.drawTiltSides({body, corner}, s * kThick * 0.48f, tone(0.22f));
    ren.drawRoundedGradient(body, tone(0.27f), tone(0.16f), corner);
    ren.drawRoundedRectOutline(body, p.white(0.20f), corner, px);
    drawCassetteLabel(p, body, named);
    drawCassetteScrews(p, body);
    drawSheen(p, Rect{body.x + w * 0.065f, body.y + s * 0.075f, w * 0.87f, s * 0.66f}.shrunk(s * 0.015f),
              0.42f - p.face.lean.x * 1.1f, 0.20f);
    const float footTop = body.y + s * kCassetteFootTop, footEnd = body.bottom() - s * 0.004f;
    const Silhouette foot{{{body.x + w * 0.83f, footEnd}, s * 0.015f}, {{body.x + w * 0.17f, footEnd}, s * 0.015f},
                          {{body.x + w * 0.22f, footTop}, s * 0.02f}, {{body.x + w * 0.78f, footTop}, s * 0.02f}};
    at(kFoot);
    ren.drawTiltSides(foot, s * kFoot, tone(0.24f));
    ren.drawSilhouette(foot, tone(0.31f), tone(0.22f));
    drawCassetteHoles(p, body);
    ren.endTilt();
}

void drawPauseBadge(const Pen& p, const Rect& area) {
    const float badge = p.px(24.f);
    const Vec2 c{area.right() - p.px(8.f) - badge * 0.5f, area.y + p.px(8.f) + badge * 0.5f};
    p.ren.drawCircle(c, badge * 0.5f, p.black(0.50f), 32);
    p.icon(0xE034, c, 16.f, p.white());
}

// How a tile leans, as the turntable and the sleeve take it: all the way is 1.
Vec2 stickOf(const Vec2& lean) {
    return {std::clamp(lean.x / 0.90f, -1.f, 1.f), std::clamp(lean.y / 0.65f, -1.f, 1.f)};
}

SleeveArt sleeveOf(const WidgetFace& face, const FaceLive& live) {
    if (face.type == WidgetType::NowPlaying) // (alone on its tile, it has only that cell)
        return {live.songCover, live.discOne, live.discTwo, live.discAngle, isBare(face, live) ? 0.30f : 0.44f};
    const bool pin = face.pinned;
    // A pinned one was a cover before there were styles, and the others a record.
    const bool record = pin ? face.style == 1 : static_cast<PlaylistStyle>(face.style) == PlaylistStyle::Record;
    // As a cover, its record only looks out until it plays.
    return {pin ? face.picture : live.listCover, pin ? face.discOne : live.listOne, pin ? face.discTwo : live.listTwo,
            face.recordAngle, record ? 0.30f : 0.09f + 0.21f * std::clamp(face.recordOut, 0.f, 1.f), face.dimmed};
}

// The machine alone fills its tile: how large it is there.
float bareSide(Solid solid, const Rect& card) {
    const float cell = std::min(card.width, card.height);
    return cell * (solid == Solid::Turntable ? 0.98f : solid == Solid::Sleeve ? 0.854f : 0.694f);
}

void drawSolid(const Pen& p, Solid solid, const Vec2& centre, float side) {
    if (solid == Solid::Cassette) drawCassette3d(p, centre, side, true);
    else if (solid == Solid::Turntable)
        drawTurntable3d(p.ren, p.face, p.live, centre, side, stickOf(p.face.lean), 0.f, 0.f, p.a);
    else
        drawSleeve3d(p.ren, p.face, p.live, sleeveOf(p.face, p.live), centre, side, stickOf(p.face.lean), 0.f, 0.f, p.a);
}

// On a card, as large as it fits there.
void drawSolidIn(const Pen& p, Solid solid, const Rect& area) {
    const Vec2 room = solid == Solid::Turntable ? Vec2{1.08f, 0.88f}
        : solid == Solid::Sleeve ? Vec2{1.48f, 1.10f} : Vec2{kCassetteShape * 1.06f, 1.12f};
    drawSolid(p, solid, area.center(), std::min(area.height / room.y, area.width / room.x));
}

// The art of the style. `alone`: it is the whole tile.
void drawMusicArt(const Pen& p, const Rect& area, bool alone) {
    if (const Solid solid = solidOf(p.face, p.live); solid != Solid::None) {
        drawSolidIn(p, solid, area);
        return;
    }
    switch (static_cast<MusicStyle>(p.face.style)) {
        case MusicStyle::Turntable: drawTurntable(p, area); return;
        case MusicStyle::Sleeve: drawSleeve(p, area); return;
        case MusicStyle::Cassette: drawCassette(p, area, !alone); return;
        case MusicStyle::Cover: break;
    }
    p.picture(p.live.songCover, area, alone ? p.radius : p.px(12.f));
    if (!valid(p.live.songCover))
        p.icon(0xE405, area.center(), alone ? 52.f : 40.f, p.ink(0.40f));
}

// Shared by HOME's touch and the drawing: the three controls of 4x2.
Vec2 musicControl(const Rect& card, int which) { // -1, 0, 1
    const float k = card.height / (kUnit * 2.f + 20.f);
    const float left = card.x + card.height + 4.f * k, right = card.right() - 16.f * k;
    return {(left + right) * 0.5f + static_cast<float>(which) * 76.f * k, card.bottom() - 40.f * k};
}

void drawMusicProgress(const Pen& p, const Rect& area) { // the bar, then its time under it
    if (p.live.songProgress < 0.f) return;
    const float h = p.px(4.f);
    const Rect track{area.x, area.y, area.width, h};
    p.bar(track, p.live.songProgress, p.ink(0.90f));
    p.ren.drawCircle({track.x + track.width * std::clamp(p.live.songProgress, 0.f, 1.f), track.y + h * 0.5f},
                     h * 1.3f, p.ink(1.f), 20);
    p.line(p.live.songTime, {area.x, track.bottom() + p.px(4.f), area.width, p.px(16.f)}, 12.f, p.soft());
}

void drawMusic(const Pen& p) {
    const auto& l = p.live;
    const bool cover = static_cast<MusicStyle>(p.face.style) == MusicStyle::Cover;
    if (p.face.columns == 1) {
        if (cover) {
            if (!valid(l.songCover)) p.background();
            drawMusicArt(p, p.card, true);
            if (!l.hasSong && !valid(l.songCover))
                p.line(l.songTitle, {p.card.x + p.px(8.f), p.card.bottom() - p.px(30.f), p.card.width - p.px(16.f), p.px(22.f)},
                       13.f, p.soft(), Align::Center);
            const Rect bars{p.card.x + p.px(8.f), p.card.bottom() - p.px(8.f) - p.card.height * 0.38f,
                            p.card.width - p.px(16.f), p.card.height * 0.38f};
            if (l.songPlaying) {
                // A shadow keeps them readable on a bright cover.
                p.spectrum({bars.x + 1.f, bars.y + 1.f, bars.width, bars.height}, Color(0.f, 0.f, 0.f, 1.f), 0.20f, 0.30f);
                p.spectrum(bars, Color::white(), 0.55f, 0.95f);
            }
            if (l.hasSong && !l.songPlaying) drawPauseBadge(p, p.card);
        } else {
            p.background();
            drawMusicArt(p, p.inside(8.f), true);
        }
        return;
    }
    p.background();

    if (p.face.columns >= 4) { // the player, whole
        const Rect art = Rect{p.card.x, p.card.y, p.card.height, p.card.height}.shrunk(p.px(16.f));
        drawMusicArt(p, art, false);
        const float x = p.card.x + p.card.height + p.px(4.f), w = p.card.right() - p.px(16.f) - x;
        p.line(l.songHeader, {x, p.card.y + p.px(16.f), w, p.px(20.f)}, 14.f, p.soft());
        p.line(l.songTitle, {x, p.card.y + p.px(40.f), w, p.px(34.f)}, 26.f, p.ink());
        p.line(l.songArtist, {x, p.card.y + p.px(76.f), w, p.px(24.f)}, 17.f, p.soft());
        const float barsTop = p.card.y + p.px(110.f), progressTop = p.card.bottom() - p.px(118.f);
        const float nextTop = progressTop - p.px(32.f);
        const bool next = !l.nextSong.empty();
        p.spectrum({x, barsTop, w, (next ? nextTop : progressTop) - p.px(8.f) - barsTop}, p.ink(1.f), 0.22f, 0.80f);
        if (next)
            p.line(tr("widget.next_song", "Next") + ": " + l.nextSong, {x, nextTop, w, p.px(22.f)}, 14.f, p.soft());
        drawMusicProgress(p, {x, progressTop, w, p.px(24.f)});
        const Vec2 play = musicControl(p.card, 0);
        p.ren.drawCircle(play, p.px(26.f), p.accent(0.92f), 48);
        p.icon(l.songPlaying ? 0xE034 : 0xE037, play, 34.f, p.onAccent());
        p.icon(0xE045, musicControl(p.card, -1), 34.f, p.ink());
        p.icon(0xE044, musicControl(p.card, 1), 34.f, p.ink());
        return;
    }

    if (p.face.rows >= 2) {
        const float pad = p.px(12.f), w = p.card.width - pad * 2.f;
        const float top = p.header(l.songHeader) + p.px(6.f);
        const float progressTop = p.card.bottom() - pad - p.px(24.f);
        if (cover) { // the cover beside its song, then the bars
            const float side = p.card.width * 0.42f;
            const Rect art{p.card.x + pad, top, side, side};
            drawMusicArt(p, art, false);
            const float x = art.right() + pad, tw = p.card.right() - pad - x, mid = art.y + side * 0.5f;
            p.line(l.songTitle, {x, mid - p.px(27.f), tw, p.px(28.f)}, 18.f, p.ink());
            p.line(l.songArtist, {x, mid + p.px(2.f), tw, p.px(22.f)}, 14.f, p.soft());
            p.spectrum({p.card.x + pad, art.bottom() + p.px(8.f), w, progressTop - p.px(10.f) - art.bottom() - p.px(8.f)},
                       p.ink(1.f), 0.22f, 0.82f);
        } else { // the machine is the picture; its song under it
            const float textTop = progressTop - p.px(56.f);
            drawMusicArt(p, {p.card.x + pad, top, w, textTop - p.px(6.f) - top}, false);
            p.line(l.songTitle, {p.card.x + pad, textTop, w, p.px(26.f)}, 18.f, p.ink(), Align::Center);
            p.line(l.songArtist, {p.card.x + pad, textTop + p.px(26.f), w, p.px(20.f)}, 14.f, p.soft(), Align::Center);
        }
        drawMusicProgress(p, {p.card.x + pad, progressTop, w, p.px(24.f)});
        return;
    }

    // 2x1: the art at the left, its song beside it.
    const float pad = p.px(12.f);
    if (cover) {
        const float top = p.header(l.songHeader) + p.px(4.f), h = p.card.bottom() - pad - top;
        const float side = std::min(h, p.card.width * 0.32f);
        const Rect art{p.card.x + pad, top + (h - side) * 0.5f, side, side};
        const float x = art.right() + pad, w = p.card.right() - pad - x, mid = art.y + side * 0.5f;
        // Faint, behind the name: rising from the card's floor.
        if (l.bars && l.songPlaying)
            p.spectrum({x, p.card.bottom() - p.px(6.f) - p.card.height * 0.60f, w, p.card.height * 0.60f}, p.ink(1.f), 0.06f, 0.30f);
        drawMusicArt(p, art, false);
        p.line(l.songTitle, {x, mid - p.px(25.f), w, p.px(26.f)}, 18.f, p.ink());
        p.line(l.songArtist, {x, mid + p.px(2.f), w, p.px(22.f)}, 15.f, p.soft());
        return;
    }
    const bool square = static_cast<MusicStyle>(p.face.style) == MusicStyle::Turntable;
    const float h = p.card.height - p.px(16.f);
    const Rect art{p.card.x + p.px(8.f), p.card.y + p.px(8.f), square ? h : std::min(h * 1.45f, p.card.width * 0.54f), h};
    drawMusicArt(p, art, false);
    const float x = art.right() + p.px(10.f), w = p.card.right() - pad - x, mid = p.card.y + p.card.height * 0.5f;
    p.line(l.songHeader, {x, mid - p.px(50.f), w, p.px(18.f)}, 12.f, p.soft());
    p.line(l.songTitle, {x, mid - p.px(27.f), w, p.px(26.f)}, 18.f, p.ink());
    p.line(l.songArtist, {x, mid, w, p.px(22.f)}, 14.f, p.soft());
    if (l.songProgress >= 0.f) p.bar({x, mid + p.px(34.f), w, p.px(4.f)}, l.songProgress, p.ink(0.90f));
}

void drawPlaylist(const Pen& p) {
    // One fixed playlist, or your library's, one at a time.
    const bool pin = p.face.pinned;
    const nxui::Texture* picture = pin ? p.face.picture : p.live.listCover;
    const std::string& name = pin ? p.face.caption : p.live.listName;
    const std::string& detail = pin ? p.face.detail : p.live.listDetail;
    const bool record = pin || static_cast<PlaylistStyle>(p.face.style) == PlaylistStyle::Record;
    const bool solid = solidOf(p.face, p.live) != Solid::None;
    p.background();
    const auto art = [&](const Rect& area) {
        if (solid) {
            drawSolidIn(p, Solid::Sleeve, area);
            return;
        }
        const float side = std::min(area.width / 1.16f, area.height);
        const Rect front{area.x + (area.width - side * 1.16f) * 0.5f, area.y + (area.height - side) * 0.5f, side, side};
        if (record) { // a pile of them, the one on top with its picture
            for (int i = 2; i > 0; --i) {
                const Vec2 c{front.x + side * (0.5f + 0.08f * static_cast<float>(i)), front.y + side * 0.5f};
                p.ren.drawCircle(c, side * 0.48f, p.fade(kVinyl, 0.75f), 64);
                p.ren.drawRoundedRectOutline({c.x - side * 0.48f, c.y - side * 0.48f, side * 0.96f, side * 0.96f},
                                             p.white(0.18f), side * 0.48f, std::max(1.f, p.px(1.f)));
            }
            drawRecord(p, {front.x + side * 0.5f, front.y + side * 0.5f}, side * 0.48f, 0.f, picture);
        } else {
            for (int i = 2; i > 0; --i) {
                const float less = side * 0.07f * static_cast<float>(i);
                p.ren.drawRoundedRect({front.x + side * 0.08f * static_cast<float>(i) + less, front.y + less,
                                       side - less, side - less * 2.f},
                                      p.accent(0.42f - 0.12f * static_cast<float>(i)), side * 0.06f);
            }
            if (valid(picture)) p.picture(picture, front, side * 0.06f);
            else {
                p.ren.drawRoundedRect(front, p.face.light ? Color(0.93f, 0.94f, 0.96f, p.a) : Color(0.20f, 0.21f, 0.25f, p.a), side * 0.06f);
                p.icon(0xE03D, front.center(), side * 0.40f / p.k, p.ink(0.45f));
            }
        }
        if (p.face.dimmed) p.ren.drawRoundedRect(front, p.black(0.55f), record ? side * 0.5f : side * 0.06f);
    };
    const float pad = p.px(12.f), w = p.card.width - pad * 2.f;
    if (p.face.columns == 1 && p.face.rows == 1) {
        const float foot = p.card.bottom() - p.px(30.f);
        art({p.card.x + pad, p.card.y + p.px(10.f), w, foot - p.card.y - p.px(14.f)});
        p.line(name, {p.card.x + p.px(8.f), foot, p.card.width - p.px(16.f), p.px(22.f)}, 14.f, p.ink(), Align::Center);
        return;
    }
    const std::string header = pin ? p.face.header : p.live.listHeader;
    if (solid && p.face.columns > 1 && p.face.rows == 1) { // like the song's: as tall as the card
        const float h = p.card.height - p.px(16.f);
        const Rect area{p.card.x + p.px(8.f), p.card.y + p.px(8.f), std::min(h * 1.45f, p.card.width * 0.54f), h};
        art(area);
        const float x = area.right() + p.px(10.f), tw = p.card.right() - pad - x, mid = p.card.y + p.card.height * 0.5f;
        p.line(header, {x, mid - p.px(50.f), tw, p.px(18.f)}, 12.f, p.soft());
        p.line(name, {x, mid - p.px(27.f), tw, p.px(26.f)}, 18.f, p.ink());
        p.line(detail, {x, mid, tw, p.px(22.f)}, 14.f, p.soft());
        return;
    }
    const float top = p.header(header) + p.px(4.f);
    if (p.face.rows > 1) {
        const float textTop = p.card.bottom() - p.px(62.f);
        art({p.card.x + pad, top, w, textTop - p.px(8.f) - top});
        p.line(name, {p.card.x + pad, textTop, w, p.px(28.f)}, 19.f, p.ink(), Align::Center);
        p.line(detail, {p.card.x + pad, textTop + p.px(28.f), w, p.px(20.f)}, 14.f, p.soft(), Align::Center);
        return;
    }
    const float h = p.card.bottom() - pad - top;
    const Rect area{p.card.x + pad, top, h * 1.16f, h};
    art(area);
    const float x = area.right() + pad, tw = p.card.right() - pad - x, mid = top + h * 0.5f;
    p.line(name, {x, mid - p.px(25.f), tw, p.px(26.f)}, 18.f, p.ink());
    p.line(detail, {x, mid + p.px(2.f), tw, p.px(20.f)}, 13.f, p.soft());
}

// ── Photo ──

void drawNoPicture(const Pen& p, std::uint32_t glyph) {
    p.background();
    if (p.face.loading) return;
    const Vec2 c = p.card.center();
    const float side = std::min(p.card.width, p.card.height);
    p.icon(glyph, {c.x, c.y - p.px(12.f)}, std::min(64.f, side * 0.36f / p.k), p.ink(0.42f));
    p.line(tr("widget.photo_empty", "Choose a picture"),
           {p.card.x + p.px(8.f), c.y + side * 0.16f, p.card.width - p.px(16.f), p.px(22.f)}, 14.f, p.soft(), Align::Center);
}

// An enamel pin in space, without a card: its shadow, its edge, its border and the
// picture, each along its shape. The edge is that same shape, one behind the other.
void drawPin(const Pen& p) {
    const auto* picture = p.face.picture;
    if (!valid(picture)) {
        if (!p.face.loading) drawNoPicture(p, 0xF10D); // push_pin
        return;
    }
    // Room for what sticks out of the front when it is turned.
    const Rect area = containIn(p.card.shrunk(std::min(p.card.width, p.card.height) * 0.05f), aspectOf(picture, 1.f));
    const bool border = p.face.border.a > 0.f && valid(p.face.logo);
    const auto* shape = border ? p.face.logo : picture;
    const Color edge = border ? p.face.border : Color(0.62f, 0.62f, 0.62f, 1.f); // (that, of its own colours)
    const auto shade = [&](float light) { return Color(edge.r * light, edge.g * light, edge.b * light, p.a); };
    const auto moved = [&](float x, float y) { return Rect{area.x + x, area.y + y, area.width, area.height}; };
    const float depth = std::min(area.width, area.height) * 0.085f;
    const Vec2 angles{p.face.lean.x, p.face.lean.y + 0.22f}; // at rest it looks up a little: its foot shows

    p.ren.beginTilt({area.center(), angles});
    p.ren.setTiltHeight(-depth);
    if (p.face.halo > 0.01f && valid(p.face.logo)) { // around the front and the back of it
        const auto grown = [&](float by, const Color& color) {
            constexpr int kSteps = 12;
            for (const float z : {-depth, 0.f}) {
                p.ren.setTiltHeight(z);
                for (int i = 0; i < kSteps; ++i) {
                    const float a = kTau * static_cast<float>(i) / kSteps;
                    p.ren.drawTexture(p.face.logo, moved(std::cos(a) * by, std::sin(a) * by), color);
                }
            }
        };
        grown((border ? 6.f : 2.f) * p.face.halo, p.accent());
        if (border) // so that it reads on one like it
            grown(2.2f * p.face.halo, Color(0.04f, 0.06f, 0.09f, p.a));
        p.ren.setTiltHeight(-depth);
    } else {
        p.ren.drawTexture(shape, moved(0.f, depth * 0.7f), p.black(0.30f));
    }
    // As many as leave no steps between them.
    const float seen = depth * (std::fabs(std::sin(angles.x)) + std::fabs(std::sin(angles.y)));
    const int layers = std::clamp(static_cast<int>(std::ceil(seen)), 1, 14);
    for (int i = layers; i > 0; --i) {
        const float back = static_cast<float>(i) / static_cast<float>(layers);
        p.ren.setTiltHeight(-depth * back);
        p.ren.drawTexture(shape, area, shade(0.66f - 0.22f * back));
    }
    p.ren.setTiltHeight(0.f);
    if (border) { // light on its upper side
        const Color lit = Color::lerp(edge, Color::white(), 0.55f);
        p.ren.drawTexture(shape, area, lit.withAlpha(p.a));
        p.ren.drawTexture(shape, moved(0.f, std::max(0.8f, depth * 0.10f)), shade(1.f));
    }
    p.ren.setTiltHeight(depth * 0.12f);
    p.ren.drawTexture(picture, area, p.white(1.f));
    // The shine of the enamel goes across as it turns, in strips of its own shape.
    constexpr int kStrips = 64;
    const float shine = 0.30f - angles.x * 1.5f + p.face.lean.y * 0.4f;
    const float w = static_cast<float>(shape->width()), h = static_cast<float>(shape->height());
    if (border)
        for (int i = 0; i < kStrips; ++i) {
            const float at = (static_cast<float>(i) + 0.5f) / kStrips, off = (at - shine) / 0.15f;
            const float light = 0.22f * std::exp(-off * off);
            if (light < 0.004f) continue;
            p.ren.drawTextureSub(shape, {w * i / kStrips, 0.f, w / kStrips, h},
                                 {area.x + area.width * i / kStrips, area.y, area.width / kStrips, area.height},
                                 p.white(light));
        }
    p.ren.endTilt();
}

void drawPicture(const Pen& p) {
    const auto* picture = p.face.picture;
    if (!valid(picture)) {
        drawNoPicture(p, 0xE3F4);
        return;
    }
    Rect area = p.card;
    if (p.face.fill) {
        p.ren.drawTextureSubRounded(picture, coverPart(*picture, area, p.face.zoom, p.face.focusX, p.face.focusY),
                                    area, p.radius, p.white(1.f));
    } else {
        area = containIn(p.card, aspectOf(picture, 1.f));
        p.ren.drawTextureRounded(picture, area, p.radius, p.white(1.f));
    }
    if (p.face.dimmed) p.ren.drawRoundedRect(area, p.black(0.55f), p.radius);
    if (valid(p.face.logo)) {
        p.ren.drawRoundedGradient(area, p.black(0.f), p.black(0.42f), p.radius);
        const Rect room{area.x + area.width * 0.08f, area.bottom() - area.height * 0.40f,
                        area.width * 0.84f, area.height * 0.32f};
        p.ren.drawTexture(p.face.logo, containIn(room, aspectOf(p.face.logo, 1.f)), p.white(1.f));
    }
    if (!p.face.caption.empty()) {
        const Rect strip{area.x, area.bottom() - p.px(30.f), area.width, p.px(30.f)};
        p.ren.pushClipRect(strip); // the card's own round corners at its foot
        p.ren.drawRoundedRect(area, p.black(0.58f), p.radius);
        p.ren.popClipRect();
        p.line(p.face.caption, {strip.x + p.px(8.f), strip.y, strip.width - p.px(16.f), strip.height}, 14.f, p.white(), Align::Center);
    }
}

// Framed: a moulding with its mitred corners, a mat and the picture behind its
// glass, in space. It fills its tile, so the ring around it knows its shape.
void drawFramed(const Pen& p) {
    auto& ren = p.ren;
    const Rect body = p.card;
    const float s = std::min(body.width, body.height), depth = s * kFrameDepth;
    const Color& paint = p.face.border;
    // Light from above: each side of the moulding takes its own.
    const auto shade = [&](float light) {
        const auto one = [light](float v) { return std::min(1.f, v * light + std::max(0.f, light - 1.f) * 0.25f); };
        return Color(one(paint.r), one(paint.g), one(paint.b), p.a);
    };
    const auto border = [&](const Rect& out, const Rect& in, float top, float side, float foot) {
        const Vec2 o[] = {{out.x, out.y}, {out.right(), out.y}, {out.right(), out.bottom()}, {out.x, out.bottom()}};
        const Vec2 i[] = {{in.x, in.y}, {in.right(), in.y}, {in.right(), in.bottom()}, {in.x, in.bottom()}};
        const float lights[] = {top, side, foot, side * 0.95f};
        for (int n = 0; n < 4; ++n) {
            const int m = (n + 1) % 4;
            ren.drawTriangle(o[n], o[m], i[m], shade(lights[n]));
            ren.drawTriangle(o[n], i[m], i[n], shade(lights[n]));
        }
    };
    const Rect ridge = body.shrunk(s * 0.030f), lip = body.shrunk(s * 0.070f), opening = body.shrunk(s * 0.085f);
    const Rect art = opening.shrunk(s * 0.055f);

    ren.beginTilt({body.center(), p.face.lean});
    ren.setTiltHeight(-depth); // its shadow, on what is behind
    for (const float out : {0.035f, 0.022f, 0.010f})
        ren.drawRoundedRect(Rect{body.x + s * 0.012f, body.y + s * 0.030f, body.width, body.height}.expanded(s * out),
                            p.black(0.10f), s * (0.02f + out));
    // The mat and the picture, deeper than the moulding that covers their edge.
    ren.setTiltHeight(-depth * 0.35f);
    ren.drawRect(lip, p.fade(kPaper));
    if (!valid(p.face.picture) && !p.face.light) // so that what it says reads
        ren.drawRect(art, Color(0.17f, 0.18f, 0.21f, p.a));
    drawPicture({ren, p.face, p.live, art, s * 0.006f, p.k, p.a});
    if (p.face.fill) ren.drawRoundedRectOutline(art.expanded(s * 0.008f), p.black(0.16f), s * 0.006f, std::max(1.f, s * 0.008f)); // its bevel
    const float under = s * 0.035f; // the moulding's shadow on the mat
    const Rect inner = opening.shrunk(-s * 0.005f);
    ren.drawGradientRect({inner.x, inner.y, inner.width, under}, p.black(0.34f), p.black(0.f));
    ren.drawRect({inner.x, inner.y, s * 0.012f, inner.height}, p.black(0.12f));
    drawSheen(p, inner, 0.70f - p.face.lean.x * 1.2f, 0.17f);
    ren.setTiltHeight(0.f);
    ren.drawTiltSides({body, 0.f}, depth, shade(0.55f));
    border(body, ridge, 1.12f, 0.92f, 0.74f);
    border(ridge, lip, 0.98f, 0.86f, 0.90f);
    border(lip, opening, 0.52f, 0.64f, 1.18f); // the inner edge looks the other way
    ren.endTilt();
}

void drawPhoto(const Pen& p) {
    if (p.face.framed()) drawFramed(p);
    else drawPicture(p);
}

// ── The frog ──

enum class FrogMood { Awake, Dancing, Sleeping, Tired };

FrogMood frogMood(const FaceLive& l) {
    if (l.songPlaying) return FrogMood::Dancing;
    if (l.batteryPercent <= 20 && !l.batteryCharging) return FrogMood::Tired;
    return l.now.tm_hour >= 22 || l.now.tm_hour < 7 ? FrogMood::Sleeping : FrogMood::Awake;
}

std::string frogSays(const FaceLive& l, FrogMood mood) {
    if (l.hopAge < 2.f) return tr("frog.croak", "Ribbit!");
    switch (mood) {
        case FrogMood::Dancing: return tr("frog.dancing", "I love this one!");
        case FrogMood::Sleeping: return tr("frog.sleeping", "Shh... sleeping");
        case FrogMood::Tired: return tr("frog.tired", "I need to charge");
        case FrogMood::Awake: break;
    }
    return l.now.tm_hour < 12 ? tr("frog.morning", "Good morning!")
         : l.now.tm_hour < 20 ? tr("frog.afternoon", "Shall we play?")
                              : tr("frog.evening", "One more game?");
}

// `side`: the frog's own width; it sits at `seat` (the middle of its feet).
void drawFrog(const Pen& p, const Vec2& seat, float side, FrogMood mood) {
    const auto& l = p.live;
    const Color skin(0.42f, 0.76f, 0.34f, p.a), shade(0.33f, 0.64f, 0.28f, p.a), belly(0.80f, 0.92f, 0.62f, p.a);
    const Color dark(0.10f, 0.14f, 0.12f, p.a), cheek(0.98f, 0.56f, 0.55f, 0.60f * p.a);
    // The pad it sits on, with its notch.
    const Vec2 pad{seat.x, seat.y + side * 0.02f};
    p.ellipse({pad.x, pad.y + side * 0.035f}, side * 0.62f, side * 0.150f, p.black(0.16f));
    p.ellipse(pad, side * 0.62f, side * 0.145f, Color(0.20f, 0.50f, 0.32f, p.a));
    p.ellipse({pad.x, pad.y - side * 0.012f}, side * 0.57f, side * 0.120f, Color(0.27f, 0.60f, 0.38f, p.a));

    float beat = 0.f;
    if (l.bars && l.barCount > 3) beat = (l.bars[0] + l.bars[1] + l.bars[2]) / 3.f;
    float up = 0.f, sway = 0.f, squash = 0.f;
    if (mood == FrogMood::Dancing) {
        const float step = std::sin(l.time * 6.5f);
        up = std::fabs(step) * side * (0.05f + 0.07f * beat);
        sway = std::sin(l.time * 3.25f) * side * 0.05f;
        squash = (1.f - std::fabs(step)) * 0.05f;
    } else {
        squash = 0.018f * std::sin(l.time * (mood == FrogMood::Sleeping ? 1.3f : 2.1f)); // its breath
    }
    if (l.hopAge < 0.6f) up += std::sin(l.hopAge / 0.6f * kPi) * side * 0.34f;
    const float x = seat.x + sway, y = seat.y - up;
    const float bodyW = side * 0.66f * (1.f + squash), bodyH = side * 0.42f * (1.f - squash);
    const auto pill = [&](float cx, float cy, float w, float h, const Color& c) {
        p.ren.drawRoundedRect({cx - w * 0.5f, cy - h * 0.5f, w, h}, c, std::min(w, h) * 0.5f);
    };
    // Back legs, body and belly, front feet.
    for (const float s : {-1.f, 1.f}) p.ellipse({x + s * side * 0.30f, y - side * 0.10f}, side * 0.16f, side * 0.13f, shade);
    p.ellipse({x, y - bodyH * 0.52f}, bodyW * 0.5f, bodyH * 0.56f, skin);
    p.ellipse({x, y - bodyH * 0.36f}, bodyW * 0.32f, bodyH * 0.36f, belly);
    for (const float s : {-1.f, 1.f}) pill(x + s * side * 0.17f, y - side * 0.015f, side * 0.17f, side * 0.07f, shade);
    // The head, wide, over the body.
    const float headY = y - bodyH - side * 0.13f;
    p.ellipse({x, headY}, side * 0.36f, side * 0.215f, skin);
    for (const float s : {-1.f, 1.f}) {
        const Vec2 eye{x + s * side * 0.20f, headY - side * 0.17f};
        p.ren.drawCircle(eye, side * 0.125f, skin, 40);
        const bool blink = mood == FrogMood::Awake && std::fmod(l.time, 4.2f) < 0.14f;
        if (mood == FrogMood::Sleeping || blink || (mood == FrogMood::Dancing && beat > 0.55f)) {
            // Shut: a curve, down asleep and up when happy.
            const float way = mood == FrogMood::Dancing ? -1.f : 1.f;
            Vec2 last{};
            for (int i = 0; i <= 8; ++i) {
                const float t = -1.f + 0.25f * static_cast<float>(i);
                const Vec2 at{eye.x + t * side * 0.070f, eye.y + way * (1.f - t * t) * side * 0.035f};
                if (i > 0) p.ren.drawLine(last, at, dark, std::max(1.5f, side * 0.022f));
                last = at;
            }
        } else {
            p.ren.drawCircle(eye, side * 0.092f, p.white(1.f), 36);
            const float look = mood == FrogMood::Awake ? std::sin(l.time * 0.7f) * side * 0.022f : 0.f;
            p.ren.drawCircle({eye.x + look, eye.y + side * 0.008f}, side * 0.056f, dark, 28);
            p.ren.drawCircle({eye.x + look + side * 0.018f, eye.y - side * 0.014f}, side * 0.018f, p.white(1.f), 16);
            if (mood == FrogMood::Tired) { // heavy lids
                p.ren.pushClipRect({eye.x - side * 0.13f, eye.y - side * 0.13f, side * 0.26f, side * 0.125f});
                p.ren.drawCircle(eye, side * 0.105f, shade, 36);
                p.ren.popClipRect();
            }
        }
        p.ellipse({x + s * side * 0.255f, headY + side * 0.055f}, side * 0.045f, side * 0.030f, cheek);
    }
    if (l.hopAge < 0.6f || (mood == FrogMood::Dancing && beat > 0.35f)) {
        p.ellipse({x, headY + side * 0.085f}, side * 0.075f, side * 0.050f, Color(0.62f, 0.20f, 0.24f, p.a));
    } else {
        const float smile = mood == FrogMood::Tired ? -0.030f : 0.050f;
        Vec2 last{};
        for (int i = 0; i <= 10; ++i) {
            const float t = -1.f + 0.2f * static_cast<float>(i);
            const Vec2 at{x + t * side * 0.15f, headY + side * 0.065f + (1.f - t * t) * side * smile};
            if (i > 0) p.ren.drawLine(last, at, dark, std::max(1.5f, side * 0.020f));
            last = at;
        }
    }
    // What floats over it: notes, z's or a drop of sweat.
    const auto floating = [&](int i, float speed) { return std::fmod(l.time * speed + static_cast<float>(i) * 0.5f, 1.f); };
    if (mood == FrogMood::Dancing) {
        for (int i = 0; i < 2; ++i) {
            const float t = floating(i, 0.45f);
            const Vec2 at{x + (i == 0 ? -1.f : 1.f) * side * (0.44f + 0.05f * std::sin(t * 9.f)), headY - side * (0.02f + 0.30f * t)};
            p.icon(0xE405, at, side * 0.20f / p.k, p.accent(std::sin(t * kPi)));
        }
    } else if (mood == FrogMood::Sleeping && l.font) {
        for (int i = 0; i < 2; ++i) {
            const float t = floating(i, 0.28f), size = side * (0.13f + 0.10f * t);
            p.line("z", {x + side * (0.32f + 0.16f * t), headY - side * (0.16f + 0.34f * t), size * 2.f, size * 1.4f},
                   size / p.k, p.ink(0.85f * std::sin(t * kPi)));
        }
    } else if (mood == FrogMood::Tired) {
        const float t = floating(0, 0.35f);
        p.ellipse({x + side * 0.38f, headY - side * (0.12f - 0.16f * t)}, side * 0.026f, side * 0.040f,
                  Color(0.45f, 0.75f, 0.98f, 0.9f * std::sin(t * kPi) * p.a));
    }
}

void drawFrogWidget(const Pen& p) {
    p.background();
    const FrogMood mood = frogMood(p.live);
    if (p.face.columns == 1) {
        const float side = std::min(p.card.width, p.card.height);
        drawFrog(p, {p.card.x + p.card.width * 0.5f, p.card.center().y + side * 0.33f}, side * 0.74f, mood);
        return;
    }
    const std::string says = frogSays(p.live, mood);
    const auto bubble = [&](const Rect& r, const Vec2& tip, float size) {
        const Color paper = p.face.light ? Color(1.f, 1.f, 1.f, 0.92f * p.a) : Color(1.f, 1.f, 1.f, 0.16f * p.a);
        p.ren.drawRoundedRect(r, paper, std::min(p.px(16.f), r.height * 0.5f));
        const bool below = tip.y > r.bottom();
        if (below) p.ren.drawTriangle({tip.x - p.px(8.f), r.bottom()}, {tip.x + p.px(8.f), r.bottom()}, tip, paper);
        else p.ren.drawTriangle({r.x, tip.y - p.px(8.f)}, {r.x, tip.y + p.px(8.f)}, tip, paper);
        p.line(says, {r.x + p.px(10.f), r.y, r.width - p.px(20.f), r.height}, size, p.ink(), Align::Center);
    };
    if (p.face.rows == 1) {
        const float side = p.card.height * 0.76f;
        const float x = p.card.x + p.card.width * 0.27f;
        drawFrog(p, {x, p.card.center().y + p.card.height * 0.33f}, side, mood);
        const float left = p.card.x + p.card.width * 0.50f;
        const Rect r{left, p.card.center().y - p.px(24.f), p.card.right() - p.px(14.f) - left, p.px(48.f)};
        bubble(r, {left - p.px(10.f), p.card.center().y}, 16.f);
        return;
    }
    // Its pond: sky, sun or moon, and rings on the water.
    const auto& now = p.live.now;
    const bool night = now.tm_hour >= 20 || now.tm_hour < 7;
    p.ren.drawRoundedGradient(p.card, night ? Color(0.07f, 0.10f, 0.22f, p.a) : Color(0.55f, 0.82f, 0.95f, p.a),
                              night ? Color(0.10f, 0.26f, 0.32f, p.a) : Color(0.36f, 0.72f, 0.70f, p.a), p.radius);
    const Vec2 sky{p.card.right() - p.card.width * 0.17f, p.card.y + p.card.height * 0.17f};
    const float orb = p.px(17.f);
    p.ren.drawCircle(sky, orb * 1.5f, night ? p.white(0.07f) : Color(1.f, 0.92f, 0.50f, 0.28f * p.a), 40);
    p.ren.drawCircle(sky, orb, night ? Color(0.95f, 0.94f, 0.82f, p.a) : Color(1.f, 0.88f, 0.38f, p.a), 40);
    if (night) {
        constexpr float kStars[][2] = {{0.10f, 0.40f}, {0.20f, 0.52f}, {0.86f, 0.44f}, {0.93f, 0.36f}, {0.07f, 0.55f}, {0.80f, 0.55f}};
        for (int i = 0; i < 6; ++i)
            p.ren.drawCircle({p.card.x + p.card.width * kStars[i][0], p.card.y + p.card.height * kStars[i][1]}, p.px(1.6f),
                             p.white(0.45f + 0.35f * std::sin(p.live.time * 1.7f + static_cast<float>(i) * 1.9f)), 10);
    }
    const Vec2 seat{p.card.x + p.card.width * 0.5f, p.card.y + p.card.height * 0.84f};
    const float side = p.card.width * 0.56f;
    for (int i = 0; i < 2; ++i) {
        const float t = std::fmod(p.live.time * 0.22f + static_cast<float>(i) * 0.5f, 1.f);
        const float rx = side * (0.62f + 0.24f * t), ry = rx * 0.24f;
        Vec2 last{seat.x + rx, seat.y + side * 0.03f};
        for (int s = 1; s <= 48; ++s) {
            const float angle = kTau * static_cast<float>(s) / 48.f;
            const Vec2 at{seat.x + std::cos(angle) * rx, seat.y + side * 0.03f + std::sin(angle) * ry};
            p.ren.drawLine(last, at, p.white(0.34f * (1.f - t)), std::max(1.f, p.px(1.4f)));
            last = at;
        }
    }
    drawFrog(p, seat, side, mood);
    // Over a picture of its own, whatever the theme: white words.
    const float w = p.card.width * 0.56f;
    const Rect r{p.card.x + p.px(12.f), p.card.y + p.px(12.f), w, p.px(38.f)};
    p.ren.drawRoundedRect(r, p.black(0.34f), r.height * 0.5f);
    p.ren.drawTriangle({r.x + w * 0.62f, r.bottom() - 0.5f}, {r.x + w * 0.62f + p.px(16.f), r.bottom() - 0.5f},
                       {r.x + w * 0.62f + p.px(12.f), r.bottom() + p.px(11.f)}, p.black(0.34f));
    p.line(says, {r.x + p.px(12.f), r.y, r.width - p.px(24.f), r.height}, 16.f, p.white(), Align::Center);
}

// ── You, a die, the space left, a note and a day to come ──

void drawProfile(const Pen& p) {
    p.background();
    const auto& l = p.live;
    const auto avatar = [&](const Vec2& c, float r) {
        if (valid(l.userPicture))
            p.ren.drawTextureSubRounded(l.userPicture, coverPart(*l.userPicture, {0, 0, 1, 1}),
                                        {c.x - r, c.y - r, r * 2.f, r * 2.f}, r, p.white(1.f));
        else {
            p.ren.drawCircle(c, r, p.ink(0.12f), 48);
            p.icon(0xE7FD, c, r * 1.2f / p.k, p.ink(0.6f));
        }
        p.ren.drawRoundedRectOutline({c.x - r, c.y - r, r * 2.f, r * 2.f}, p.accent(), r, std::max(2.f, p.px(3.f)));
    };
    const bool ready = l.level > 0;
    const std::string level = ready ? tr("widget.profile_level", "Level") + " " + std::to_string(l.level)
                                    : tr("widget.profile_counting", "Counting...");
    const std::string points = std::to_string(l.points) + " " + tr("widget.profile_points", "points");
    const float toNext = static_cast<float>(l.points % 100) / 100.f;
    const float pad = p.px(14.f);
    if (p.face.rows == 1) {
        const float r = p.card.height * 0.32f;
        const Vec2 c{p.card.x + pad + r, p.card.center().y};
        avatar(c, r);
        const float x = c.x + r + pad, w = p.card.right() - pad - x, mid = c.y;
        p.line(l.userName, {x, mid - p.px(42.f), w, p.px(28.f)}, 20.f, p.ink());
        p.line(ready ? level + "  \xC2\xB7  " + points : level, {x, mid - p.px(12.f), w, p.px(22.f)}, 15.f, p.soft());
        if (ready) p.bar({x, mid + p.px(20.f), w, p.px(7.f)}, toNext, p.accent());
        return;
    }
    // The picture takes what the lines under it (143) leave.
    const float r = (p.card.height - p.px(143.f)) * 0.5f - pad, w = p.card.width - pad * 2.f;
    const Vec2 c{p.card.center().x, p.card.y + pad + r};
    avatar(c, r);
    float y = c.y + r + p.px(8.f);
    p.line(l.userName, {p.card.x + pad, y, w, p.px(30.f)}, 22.f, p.ink(), Align::Center);
    y += p.px(30.f);
    p.line(ready ? level + "  \xC2\xB7  " + points : level, {p.card.x + pad, y, w, p.px(22.f)}, 15.f, p.soft(), Align::Center);
    if (!ready) return;
    y += p.px(28.f);
    p.bar({p.card.x + pad, y, w, p.px(7.f)}, toNext, p.accent());
    y += p.px(16.f);
    const Color metals[3] = {{0.80f, 0.52f, 0.32f, p.a}, {0.72f, 0.75f, 0.80f, p.a}, {0.98f, 0.78f, 0.24f, p.a}};
    for (int i = 0; i < 3; ++i) { // gold first
        const int tier = 2 - i;
        const float cell = w / 3.f, x = p.card.x + pad + cell * static_cast<float>(i);
        p.ren.drawCircle({x + cell * 0.36f, y + p.px(13.f)}, p.px(9.f), metals[tier], 28);
        p.ren.drawCircle({x + cell * 0.36f, y + p.px(13.f)}, p.px(5.5f), p.white(0.35f), 24);
        p.line(std::to_string(l.medals[static_cast<std::size_t>(tier)]), {x + cell * 0.36f + p.px(14.f), y, cell * 0.6f, p.px(26.f)}, 17.f, p.ink());
    }
    y += p.px(32.f);
    if (!l.nextMedal.empty()) {
        p.line(tr("widget.profile_next", "Next") + ": " + l.nextMedal, {p.card.x + pad, y, w, p.px(20.f)}, 14.f, p.soft(), Align::Center);
        p.bar({p.card.x + pad + w * 0.2f, y + p.px(24.f), w * 0.6f, p.px(5.f)}, l.nextMedalProgress, metals[2]);
    }
}

// A cube in space, its corners round. Thrown, it hops and turns, slower and
// slower, until it is back as it was.
void drawDie(const Pen& p, const Vec2& c, float side) {
    using nxui::Silhouette;
    const float age = p.live.rollAge, left = std::max(0.f, 1.f - age / 0.9f);
    const float up = std::fabs(std::sin(age * 9.f)) * side * 0.22f * left;
    const nxui::Tilt tilt({c.x, c.y - up}, {-0.60f - 11.f * left * left + p.face.lean.x,
                                            -0.50f + 7.f * left * left + p.face.lean.y});
    const float half = side * 0.37f;
    const auto at = [&](float x, float y, float z) {
        const auto q = tilt.project(c.x + x * half, c.y - up + y * half, z * half);
        return Vec2{q.x, q.y};
    };
    const auto cross = [](const Vec2& a, const Vec2& b, const Vec2& d) {
        return (b.x - a.x) * (d.y - b.y) - (b.y - a.y) * (d.x - b.x);
    };
    for (const float r : {0.62f, 0.52f, 0.42f}) // on the table, lighter as it hops
        p.ellipse({c.x, c.y + side * 0.50f}, side * r, side * r * 0.24f, p.black(0.10f - 0.05f * left));

    // The whole of it: around its eight corners.
    std::array<Vec2, 8> corners;
    for (int i = 0; i < 8; ++i) corners[static_cast<std::size_t>(i)] = at(i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f);
    std::array<Silhouette::Corner, 8> hull;
    std::size_t count = 0;
    Vec2 now = *std::min_element(corners.begin(), corners.end(), [](const Vec2& a, const Vec2& b) { return a.x < b.x; });
    const Vec2 first = now;
    do {
        hull[count++] = {now, side * 0.09f};
        Vec2 next = corners[0];
        for (const Vec2& other : corners) {
            const bool same = std::hypot(next.x - now.x, next.y - now.y) < 0.01f;
            if (same || cross(now, next, other) < -0.001f) next = other;
        }
        now = next;
    } while (count < hull.size() && std::hypot(now.x - first.x, now.y - first.y) > 0.01f);
    p.ren.drawSilhouette(Silhouette(hull.data(), count), Color(0.93f, 0.94f, 0.97f, p.a), Color(0.68f, 0.70f, 0.76f, p.a));

    // Its faces, those that look here: `a` goes right and `b` down on each.
    const auto on = [&](int face, float a, float b) {
        switch (face) {
            case 0: return at(a, b, 1.f);   // 5, the front
            case 1: return at(-a, b, -1.f); // 2
            case 2: return at(1.f, b, -a);  // 3
            case 3: return at(-1.f, b, a);  // 4
            case 4: return at(a, -1.f, b);  // 1, on top
            default: return at(a, 1.f, -b); // 6
        }
    };
    constexpr int kValues[6] = {5, 2, 3, 4, 1, 6};
    for (int face = 0; face < 6; ++face) {
        constexpr float kIn = 0.94f;
        const std::array<Silhouette::Corner, 4> edge{{{on(face, -kIn, -kIn), side * 0.12f}, {on(face, kIn, -kIn), side * 0.12f},
                                                      {on(face, kIn, kIn), side * 0.12f}, {on(face, -kIn, kIn), side * 0.12f}}};
        if (cross(edge[0].at, edge[1].at, edge[2].at) <= side * side * 0.01f) continue; // it looks away
        const Vec2 looks = (on(face, 0.f, 0.f) - Vec2{c.x, c.y - up}) * (1.f / half);
        const float light = std::clamp(0.91f - 0.13f * looks.y - 0.08f * looks.x, 0.70f, 1.f);
        const auto lit = [&](float v) { return Color(v * light, v * light, std::min(1.f, v * light * 1.02f), p.a); };
        p.ren.drawSilhouette(Silhouette(edge.data(), edge.size()), lit(1.f), lit(0.95f));
        const auto pip = [&](float x, float y) {
            std::array<Silhouette::Corner, 12> round;
            for (std::size_t i = 0; i < round.size(); ++i) {
                const float t = kTau * static_cast<float>(i) / static_cast<float>(round.size());
                round[i] = {on(face, x + std::cos(t) * 0.17f, y + std::sin(t) * 0.17f), side};
            }
            const Color ink = p.accent();
            const Color dark(ink.r * light, ink.g * light, ink.b * light, ink.a);
            p.ren.drawSilhouette(Silhouette(round.data(), round.size()), dark, dark);
        };
        const int value = kValues[face];
        if (value % 2 == 1) pip(0.f, 0.f);
        if (value >= 2) { pip(-0.48f, -0.48f); pip(0.48f, 0.48f); }
        if (value >= 4) { pip(0.48f, -0.48f); pip(-0.48f, 0.48f); }
        if (value == 6) { pip(-0.48f, 0.f); pip(0.48f, 0.f); }
    }
}

void drawRandomGame(const Pen& p) {
    p.background();
    const std::string title = tr("widget.random_game", "What shall I play?");
    const Vec2 c = p.card.center();
    if (p.face.columns == 1) {
        const float side = std::min(p.card.width, p.card.height);
        drawDie(p, {c.x, c.y - side * 0.09f}, side * 0.46f);
        p.line(title, {p.card.x + p.px(6.f), c.y + side * 0.25f, p.card.width - p.px(12.f), p.px(22.f)}, 14.f, p.ink(), Align::Center);
        return;
    }
    const float side = p.card.height * 0.54f, x = p.card.x + p.px(24.f);
    drawDie(p, {x + side * 0.5f, c.y}, side);
    const float left = x + side + p.px(20.f), w = p.card.right() - p.px(12.f) - left;
    p.line(title, {left, c.y - p.px(26.f), w, p.px(26.f)}, 18.f, p.ink());
    p.line(tr("widget.random_hint", "A: roll the die"), {left, c.y + p.px(2.f), w, p.px(22.f)}, 14.f, p.soft());
}

std::string gigabytes(std::uint64_t bytes) {
    const double value = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    char text[24];
    std::snprintf(text, sizeof(text), value < 10.0 ? "%.1f" : "%.0f", value);
    return text;
}

void drawStorage(const Pen& p) {
    p.background();
    const auto& l = p.live;
    const auto used = [](std::uint64_t free, std::uint64_t total) {
        return total == 0 ? 0.f : 1.f - static_cast<float>(static_cast<double>(free) / static_cast<double>(total));
    };
    const auto tone = [&](float share) { return share > 0.95f ? p.fade(kAlarm) : p.accent(); };
    if (p.face.columns == 1) { // the SD, where the games go
        const float side = std::min(p.card.width, p.card.height), r = side * 0.36f;
        const Vec2 c{p.card.center().x, p.card.center().y};
        const float share = used(l.sdFree, l.sdTotal);
        p.ring(c, r, std::max(3.f, r * 0.16f), share, tone(share));
        p.line(l.sdTotal ? gigabytes(l.sdFree) : "--", {c.x - r * 0.78f, c.y - p.px(22.f), r * 1.56f, p.px(28.f)}, 24.f, p.ink(), Align::Center);
        p.line(tr("widget.storage_free", "GB free"), {c.x - r * 0.74f, c.y + p.px(6.f), r * 1.48f, p.px(18.f)}, 12.f, p.soft(), Align::Center);
        return;
    }
    const float pad = p.px(14.f), w = p.card.width - pad * 2.f;
    const auto row = [&](float y, const std::string& name, std::uint64_t free, std::uint64_t total) {
        const float share = used(free, total);
        p.line(name, {p.card.x + pad, y, w * 0.5f, p.px(24.f)}, 16.f, p.ink());
        p.line(total ? gigabytes(free) + " " + tr("widget.storage_free", "GB free") : "--",
               {p.card.x + pad + w * 0.5f, y, w * 0.5f, p.px(24.f)}, 14.f, p.soft(), Align::Right);
        p.bar({p.card.x + pad, y + p.px(28.f), w, p.px(9.f)}, share, tone(share));
    };
    const float top = p.card.center().y - p.px(50.f);
    row(top, tr("widget.storage_sd", "microSD"), l.sdFree, l.sdTotal);
    row(top + p.px(58.f), tr("widget.battery_console", "Console"), l.systemFree, l.systemTotal);
}

// A note's lines at one size. Kept: they are the same every frame.
const std::vector<std::string>& wrapped(nxui::Font& font, const std::string& text, int width) {
    static std::unordered_map<std::string, std::vector<std::string>> kept;
    std::string key = std::to_string(width) + "|" + text;
    if (const auto found = kept.find(key); found != kept.end()) return found->second;
    if (kept.size() > 48) kept.clear();
    std::vector<std::string> lines(1);
    const auto fits = [&](const std::string& line) { return font.measure(line).x <= static_cast<float>(width); };
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '\n') { lines.emplace_back(); ++i; continue; }
        // A word with its space; Chinese and Japanese break at any character.
        std::size_t end = i;
        while (end < text.size() && text[end] != ' ' && text[end] != '\n'
               && (static_cast<unsigned char>(text[end]) < 0xE3 || end == i)) {
            ++end;
            while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) ++end;
            if (static_cast<unsigned char>(text[i]) >= 0xE3) break;
        }
        if (end < text.size() && text[end] == ' ') ++end;
        const std::string word = text.substr(i, std::max<std::size_t>(1, end - i));
        i += word.size();
        if (!lines.back().empty() && !fits(lines.back() + word)) lines.emplace_back();
        if (fits(lines.back() + word)) { lines.back() += word; continue; }
        // Longer than a line on its own.
        for (std::size_t at = 0; at < word.size();) {
            std::size_t next = at + 1;
            while (next < word.size() && (static_cast<unsigned char>(word[next]) & 0xC0) == 0x80) ++next;
            const std::string letter = word.substr(at, next - at);
            if (!lines.back().empty() && !fits(lines.back() + letter)) lines.emplace_back();
            lines.back() += letter;
            at = next;
        }
    }
    return kept.emplace(std::move(key), std::move(lines)).first->second;
}

void drawNote(const Pen& p) {
    p.ren.drawRoundedRect(p.card, p.accent(0.24f), p.radius);
    if (!p.live.font) return;
    const Rect in = p.inside(p.face.rows > 1 ? 18.f : 12.f);
    if (p.face.text.empty()) {
        const Vec2 c = p.card.center();
        p.icon(0xE3C9, {c.x, c.y - p.px(14.f)}, 38.f, p.ink(0.45f));
        p.line(tr("widget.note_empty", "A: write a note"), {in.x, c.y + p.px(16.f), in.width, p.px(22.f)}, 14.f, p.soft(), Align::Center);
        return;
    }
    // As large as it fits whole; at the smallest, what does not fit is cut.
    // The width in font units is rounded, so the focus zoom keeps the lines.
    static constexpr float kSizes[] = {26.f, 22.f, 19.f, 16.f, 14.f};
    for (const float size : kSizes) {
        const float unit = 24.f / size; // font pixels per design pixel
        const auto& lines = wrapped(*p.live.font, p.face.text, static_cast<int>(in.width / p.k * unit + 0.5f));
        const float lineH = p.px(size * 1.28f);
        const int room = std::max(1, static_cast<int>(in.height / lineH + 0.02f));
        const int count = static_cast<int>(lines.size());
        if (count > room && size != std::end(kSizes)[-1]) continue;
        const int shown = std::min(count, room);
        float y = in.y + (in.height - lineH * static_cast<float>(shown)) * 0.5f;
        for (int i = 0; i < shown; ++i, y += lineH) {
            const bool cut = i == shown - 1 && count > room;
            p.line(cut ? lines[static_cast<std::size_t>(i)] + "..." : lines[static_cast<std::size_t>(i)],
                   {in.x, y, in.width + p.px(2.f), lineH}, size, p.ink(), Align::Center);
        }
        return;
    }
}

void drawCountdown(const Pen& p) {
    p.background();
    const auto& now = p.live.now;
    const std::string name = p.face.text.empty() ? tr("widget.countdown", "Countdown") : p.face.text;
    if (p.face.date == 0) {
        const Vec2 c = p.card.center();
        p.icon(0xE878, {c.x, c.y - p.px(14.f)}, 40.f, p.ink(0.45f));
        p.line(tr("widget.countdown_empty", "Choose a date"), {p.card.x + p.px(8.f), c.y + p.px(16.f), p.card.width - p.px(16.f), p.px(22.f)},
               14.f, p.soft(), Align::Center);
        return;
    }
    const int days = daysUntil(p.face.date, now.tm_year + 1900, now.tm_mon + 1, now.tm_mday);
    const std::string figure = days == 0 ? tr("widget.countdown_today", "Today!") : std::to_string(std::abs(days));
    const std::string unit = days == 0 ? std::string()
        : days < 0 ? tr("widget.countdown_ago", "days ago")
        : days == 1 ? tr("widget.countdown_day", "day left") : tr("widget.countdown_days", "days left");
    const float size = days == 0 ? 28.f : 48.f;
    const auto number = [&](const Rect& r) {
        const float h = r.height;
        p.line(figure, {r.x, r.y + (days == 0 ? 0.f : 0.f), r.width, days == 0 ? h : h * 0.70f}, size, p.accent(), Align::Center);
        p.line(unit, {r.x, r.y + h * 0.70f, r.width, h * 0.26f}, 14.f, p.soft(), Align::Center);
    };
    const Rect in = p.inside(10.f);
    if (p.face.columns == 1) {
        p.line(name, {in.x, in.y, in.width, p.px(24.f)}, 15.f, p.ink(), Align::Center);
        number({in.x, in.y + p.px(26.f), in.width, in.height - p.px(28.f)});
        return;
    }
    number({in.x, in.y + p.px(12.f), in.width * 0.42f, in.height - p.px(22.f)});
    p.ren.drawRect({in.x + in.width * 0.45f, in.y + in.height * 0.2f, std::max(1.f, p.px(1.5f)), in.height * 0.6f}, p.ink(0.16f));
    const float x = in.x + in.width * 0.50f, w = in.right() - x, mid = in.center().y;
    p.line(name, {x, mid - p.px(27.f), w, p.px(28.f)}, 20.f, p.ink());
    p.line(dayAndMonth(p.face.date / 100 % 100 - 1, p.face.date % 100, p.face.date / 10000),
           {x, mid + p.px(3.f), w, p.px(22.f)}, 14.f, p.soft());
}

} // namespace

std::string weekdayName(int weekday) {
    static constexpr const char* kKeys[7][2] = {
        {"lockscreen.sunday", "Sunday"},       {"lockscreen.monday", "Monday"},
        {"lockscreen.tuesday", "Tuesday"},     {"lockscreen.wednesday", "Wednesday"},
        {"lockscreen.thursday", "Thursday"},   {"lockscreen.friday", "Friday"},
        {"lockscreen.saturday", "Saturday"},
    };
    const auto& day = kKeys[(weekday % 7 + 7) % 7];
    return tr(day[0], day[1]);
}

std::string dayAndMonth(int month, int day, int year) {
    return writtenDate(year != 0 ? tr("calendar.day_month_year", "%m %d, %y") : tr("calendar.day_month", "%m %d"),
                       "calendar.months_in_date", year, month, day);
}

// ── The turntable in space ──

// Lying on a table, tilted back and a little to a side; and how far the stick
// takes it, as much to one side as to the other.
const Vec2 kDeckTurn{-0.24f, 0.68f}, kDeckFar{0.85f, 0.52f};

Vec2 deckAngles(const Vec2& lean) {
    return {kDeckTurn.x + lean.x * (kDeckFar.x - kDeckTurn.x * (lean.x > 0.f ? 1.f : -1.f)),
            kDeckTurn.y + lean.y * kDeckFar.y};
}

constexpr float kDeckThick = 0.11f, kDeckCorner = 0.055f;
Rect deckBody(const Vec2& centre, float s) { return {centre.x - s * 0.5f, centre.y - s * 0.45f, s, s * 0.90f}; }
Vec2 deckPivot(const Rect& body, float s) { return {body.x + s * 0.915f, body.y + s * 0.125f}; }

// Standing, half turned to show its edge; the stick takes it as far to every side.
Vec2 sleeveAngles(const Vec2& lean) {
    const auto toward = [](float rest, float far, float by) { return rest + (std::copysign(far, by) - rest) * std::fabs(by); };
    return {toward(0.38f, 0.90f, lean.x), toward(0.10f, 0.60f, lean.y)};
}

constexpr float kSleeveThick = 0.045f, kSleeveCorner = 0.022f, kSleeveRecord = 0.47f;
struct SleevePlace {
    Vec2 centre;
    Rect art;
    Vec2 record; // its middle
};
SleevePlace sleevePlace(Vec2 centre, float s, float out, float whole) { // `whole`: once it is all out
    centre.x += s * 0.069f; // the half that is farther looks narrower
    const Rect art{centre.x - s * (0.5f + whole * 0.5f), centre.y - s * 0.5f, s, s};
    return {centre, art, {art.center().x + s * out, centre.y}};
}

Vec2 turntableLean(Vec2 lean, float stickX, float stickY, float dt) {
    const auto axis = [](float v) { // a dead zone, then all the way
        return std::copysign(std::clamp((std::fabs(v) - 0.15f) / 0.80f, 0.f, 1.f), v);
    };
    return lean + (Vec2{axis(stickX), axis(stickY)} - lean) * std::min(1.f, dt * 9.f);
}

// From the table up, each thing at its height: every measure is of the side.
void drawTurntable3d(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live, Vec2 centre,
                     float s, Vec2 lean, float load, float loadAngle, float opacity) {
    using nxui::Silhouette;
    if (opacity <= 0.01f) return;
    const Pen p{ren, face, live, {centre.x - s * 0.5f, centre.y - s * 0.5f, s, s}, 0.f, s / kUnit, opacity};
    const auto at = [&](float z) { ren.setTiltHeight(z * s); };
    const auto cylinder = [&](const Vec2& c, float r, float top, float high, const Color& side, const Color& face) {
        at(top);
        ren.drawTiltSides(Silhouette::circle(c, r), high * s, side.withAlpha(opacity));
        ren.drawCircle(c, r, face.withAlpha(opacity), 72);
    };
    const Color shell = face.light ? Color(0.86f, 0.87f, 0.90f, opacity) : Color(0.17f, 0.18f, 0.22f, opacity);
    const Color shellTop = face.light ? Color(0.98f, 0.98f, 0.99f, opacity) : Color(0.29f, 0.30f, 0.35f, opacity);
    const Color dark(0.30f, 0.32f, 0.36f, 1.f), steel(0.62f, 0.64f, 0.69f, 1.f), metal(0.82f, 0.84f, 0.88f, 1.f);
    const Rect body = deckBody(centre, s);
    const float corner = s * kDeckCorner, r = s * 0.385f;
    const Vec2 c{body.x + s * 0.43f, centre.y};

    ren.beginTilt({centre, deckAngles(lean)});
    at(-0.12f); // its shadow, on the table: gone as it is picked up
    const float laid = 1.f - 0.8f * std::min(1.f, std::hypot(lean.x, lean.y));
    for (const float out : {0.075f, 0.060f, 0.045f, 0.030f, 0.015f})
        ren.drawRoundedRect(body.expanded(s * out), p.black(0.075f * laid), corner + s * out);
    at(0.f);
    ren.drawTiltSides({body, corner}, s * kDeckThick, shell);
    ren.drawRoundedGradient(body, shellTop, shell, corner);
    ren.drawRoundedRectOutline(body, p.white(face.light ? 0.70f : 0.16f), corner, std::max(1.f, p.px(1.f)));

    // The start button, lit while it plays.
    const Vec2 button{body.x + s * 0.075f, body.bottom() - s * 0.075f};
    ren.drawCircle(button, s * 0.036f, live.songPlaying ? kFine.withAlpha(0.55f * opacity) : p.black(0.25f), 32);
    cylinder(button, s * 0.027f, 0.012f, 0.012f, dark, steel);

    ren.drawCircle({c.x, c.y}, r * 1.09f, p.black(0.28f), 72);
    cylinder(c, r * 1.045f, 0.030f, 0.030f, dark, steel);
    cylinder(c, r, 0.042f, 0.010f, kVinyl, kVinyl);
    drawRecord(p, c, r, live.discAngle, live.songCover);
    cylinder(c, s * 0.008f, 0.058f, 0.016f, steel, metal);
    if (load > 0.01f) {
        at(0.f);
        QuickSettingsOverlay::drawLoadingComet(ren, c, r * 1.045f + 8.f, loadAngle, p.accent(load));
    }

    // The arm: in as the song goes, up and away when it is paused.
    const Vec2 pivot = deckPivot(body, s);
    const float length = s * 0.60f, dx = c.x - pivot.x, dy = c.y - pivot.y, apart = std::sqrt(dx * dx + dy * dy);
    const float distance = r * (0.92f - 0.44f * std::clamp(live.songProgress, 0.f, 1.f));
    const float cosine = (apart * apart + length * length - distance * distance) / (2.f * apart * length);
    const float played = std::atan2(dy, dx) - std::acos(std::clamp(cosine, -1.f, 1.f));
    const float down = std::clamp(live.arm, 0.f, 1.f), rest = kPi * 0.5f, angle = rest + (played - rest) * down;
    const Vec2 way{std::cos(angle), std::sin(angle)};
    const auto along = [&](float t) { return pivot + way * (length * t); };
    cylinder(pivot, s * 0.060f, 0.055f, 0.055f, dark, steel);
    const float high = 0.085f + 0.030f * (1.f - down);
    at(0.046f);
    const Vec2 under{s * 0.012f, s * 0.020f};
    ren.drawLine(along(0.10f) + under, along(0.99f) + under, p.black(0.30f), s * 0.024f);
    const auto tube = [&](float from, float to, float width, const Color& color) {
        at(high - 0.014f);
        ren.drawLine(along(from), along(to), Color(color.r * 0.55f, color.g * 0.55f, color.b * 0.55f, opacity), width);
        at(high);
        ren.drawLine(along(from), along(to), color.withAlpha(opacity), width);
    };
    tube(-0.10f, 0.94f, s * 0.020f, metal);
    tube(-0.17f, -0.07f, s * 0.062f, dark);
    tube(0.87f, 1.f, s * 0.046f, face.accent);
    cylinder(pivot, s * 0.034f, high + 0.010f, 0.024f, steel, metal);
    ren.endTilt();
}

void drawSleeve3d(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live, const SleeveArt& sleeve,
                  Vec2 middle, float s, Vec2 lean, float load, float loadAngle, float opacity) {
    using nxui::Silhouette;
    if (opacity <= 0.01f) return;
    // Loading the next song, the record slides back into the sleeve.
    const auto [centre, art, c] = sleevePlace(middle, s, sleeve.out * (1.f - load * load * (3.f - 2.f * load)), sleeve.out);
    const Pen p{ren, face, live, {centre.x - s * 0.5f, centre.y - s * 0.5f, s, s}, 0.f, s / kUnit, opacity};
    const auto at = [&](float z) { ren.setTiltHeight(z * s); };
    constexpr float kThick = kSleeveThick;
    const float corner = s * kSleeveCorner, r = s * kSleeveRecord;
    const Color paper = Color::lerp(Color(0.80f, 0.79f, 0.77f, 1.f), sleeve.one, 0.25f).withAlpha(opacity);
    const Color inside(0.10f, 0.10f, 0.12f, opacity);

    ren.beginTilt({centre, sleeveAngles(lean)});
    at(-0.14f); // their shadow, on what is behind
    for (const float out : {0.05f, 0.035f, 0.02f, 0.005f}) {
        ren.drawRoundedRect(Rect{art.x + s * 0.02f, art.y + s * 0.045f, s, s}.expanded(s * out), p.black(0.08f), corner + s * out);
        ren.drawCircle({c.x + s * 0.02f, c.y + s * 0.045f}, r + s * out, p.black(0.08f), 72);
    }
    // The sleeve's back and edges; the right one is its mouth, dark, and the
    // record comes out of there, between the back and the cover.
    at(-kThick);
    ren.drawRoundedRect(art, inside, corner);
    at(0.f);
    ren.drawTiltSides({art, corner}, s * kThick, paper);
    const Rect mouth{art.right() - s * 0.03f, art.y + s * 0.012f, s * 0.03f, s * 0.976f};
    at(-kThick * 0.16f);
    ren.drawTiltSides({mouth, 1.f}, s * kThick * 0.68f, inside);
    at(-kThick * 0.40f);
    ren.drawTiltSides(Silhouette::circle(c, r), s * 0.012f, Color(sleeve.one.r * 0.45f, sleeve.one.g * 0.45f, sleeve.one.b * 0.45f, opacity));
    drawRecord(p, c, r, sleeve.angle, nullptr, &sleeve.one, &sleeve.two);
    at(0.f);
    if (valid(sleeve.cover)) p.picture(sleeve.cover, art, corner);
    else { // blank
        ren.drawRoundedRect(art, Color(0.17f, 0.18f, 0.20f, opacity), corner);
        if (face.type != WidgetType::NowPlaying) p.icon(0xE03D, art.center(), 0.40f * kUnit, p.white(0.45f)); // queue_music
    }
    if (sleeve.dimmed) ren.drawRoundedRect(art, p.black(0.55f), corner);
    ren.drawRoundedGradient(art, p.white(0.10f), p.black(0.10f), corner); // light from above
    ren.drawRoundedRectOutline(art, p.white(0.22f), corner, std::max(1.f, p.px(0.7f)));
    if (load > 0.01f)
        QuickSettingsOverlay::drawLoadingComet(ren, art.center(), s * 0.5f + 26.f, loadAngle, p.white(0.9f * load));
    ren.endTilt();
}

Solid solidOf(const WidgetFace& face, const FaceLive& live) {
    if (!live.music3d) return Solid::None;
    if (face.pinned || face.type == WidgetType::SpotifyPlaylists) return Solid::Sleeve;
    if (face.type != WidgetType::NowPlaying) return Solid::None;
    switch (static_cast<MusicStyle>(face.style)) {
        case MusicStyle::Turntable: return Solid::Turntable;
        case MusicStyle::Sleeve: return Solid::Sleeve;
        case MusicStyle::Cassette: return Solid::Cassette;
        case MusicStyle::Cover: break;
    }
    return Solid::None;
}

// Of the same measures as their drawings.
nxui::Silhouette solidOutline(const WidgetFace& face, const FaceLive& live, Vec2 lean, const Rect& card) {
    using nxui::Silhouette;
    const Solid solid = solidOf(face, live);
    const Vec2 centre = card.center();
    const float s = bareSide(solid, card);
    if (solid == Solid::Turntable) {
        const Rect body = deckBody(centre, s);
        const Vec2 pivot = deckPivot(body, s); // the arm's foot stands over the edge
        const float r = s * 0.040f;
        const nxui::Plate plates[] = {{{body, s * kDeckCorner}, 0.f, s * kDeckThick},
                                      {{{pivot.x - r, pivot.y - r, r * 2.f, r * 2.f}, r}, s * 0.125f, s * 0.125f}};
        return nxui::solidContour({centre, deckAngles(stickOf(lean))}, plates, 2);
    }
    if (solid == Solid::Cassette) {
        const float w = s * kCassetteShape, foot = s * kCassetteFootTop;
        const Rect body{centre.x - w * 0.5f, centre.y - s * 0.5f, w, s};
        const nxui::Plate plates[] = {{{body, s * 0.07f}, 0.f, s * kCassetteThick},
                                      {{{body.x + w * 0.17f, body.y + foot, w * 0.66f, s - foot}, 0.f},
                                       s * kCassetteFoot, s * kCassetteFoot}};
        return nxui::solidContour({centre, cassetteAngles(lean)}, plates, 2);
    }
    const float out = sleeveOf(face, live).out;
    const auto place = sleevePlace(centre, s, out, out);
    // Of the record, the half that comes out.
    constexpr int kSteps = 16;
    std::array<Silhouette::Corner, kSteps + 1> half;
    for (int i = 0; i <= kSteps; ++i) {
        const float t = kPi * (static_cast<float>(i) / kSteps - 0.5f);
        half[static_cast<std::size_t>(i)] = {place.record + Vec2{std::cos(t), std::sin(t)} * (s * kSleeveRecord)};
    }
    const nxui::Plate plates[] = {{{place.art, s * kSleeveCorner}, 0.f, s * kSleeveThick},
                                  {{half.data(), half.size()}, -s * kSleeveThick * 0.40f, s * 0.012f}};
    return nxui::solidContour({place.centre, sleeveAngles(stickOf(lean))}, plates, 2);
}

int musicControlAt(const Rect& card, Vec2 point) {
    for (const int which : {-1, 1}) {
        const Vec2 c = musicControl(card, which);
        const float reach = card.height * 0.11f;
        if (std::fabs(point.x - c.x) < reach && std::fabs(point.y - c.y) < reach * 1.2f) return which;
    }
    return 0;
}

void drawWidgetFace(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live,
                    const Rect& card, float radius, float opacity) {
    if (card.width < 8.f || card.height < 8.f || opacity <= 0.003f) return;
    if (face.columns == 1 && face.rows == 1)
        if (const Solid solid = solidOf(face, live); solid != Solid::None) { // whatever the tile's shape
            const Pen p{ren, face, live, card, radius, std::min(card.width, card.height) / kUnit, opacity};
            drawSolid(p, solid, card.center(), bareSide(solid, card));
            return;
        }
    if (face.columns == 1 && face.rows == 1 && card.width > card.height * 1.6f) {
        WidgetFace wide = face; // one row's wide tiles
        wide.columns = 2;
        drawWidgetFace(ren, wide, live, card, radius, opacity);
        return;
    }
    // Two rows also have the gap between them, hence not twice the cell.
    const float columns = static_cast<float>(std::max(1, face.columns));
    const float rows = static_cast<float>(std::max(1, face.rows));
    const float k = std::min(card.width / (columns * kUnit + (columns - 1.f) * 20.f),
                             card.height / (rows * kUnit + (rows - 1.f) * 20.f));
    const Pen p{ren, face, live, card, radius, k, opacity};
    switch (face.type) {
        case WidgetType::Clock: drawClock(p); return;
        case WidgetType::RecentlyPlayed: drawRecent(p); return;
        case WidgetType::ImagePin:
            if (face.pinned && (face.style == 1 || live.music3d)) drawPlaylist(p);
            else drawPhoto(p);
            return;
        case WidgetType::Batteries: drawBatteries(p); return;
        case WidgetType::NowPlaying: drawMusic(p); return;
        case WidgetType::Calendar: drawCalendar(p); return;
        case WidgetType::SpotifyPlaylists: drawPlaylist(p); return;
        case WidgetType::Frog: drawFrogWidget(p); return;
        case WidgetType::Profile: drawProfile(p); return;
        case WidgetType::RandomGame: drawRandomGame(p); return;
        case WidgetType::Storage: drawStorage(p); return;
        case WidgetType::Note: drawNote(p); return;
        case WidgetType::Countdown: drawCountdown(p); return;
        case WidgetType::Pin: drawPin(p); return;
    }
}

} // namespace switchu::widgets
