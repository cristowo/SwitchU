#include "BatteryWidget.hpp"
#include "BatteryDrawing.hpp"
#include "core/UiMetrics.hpp"
#include "icons/PackGlyphs.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <switch.h>
#include <cstdio>
#include <string>
#include <algorithm>
#include <cmath>

using switchu::battery_drawing::drawLightningBolt;

namespace {
// Percentage label under the battery (m_font is the 18 px small font).
constexpr float kPercentScale = ui::fontScale(ui::kLabelPx, ui::kSmallFontPx);

// Wi-Fi's dot and three arcs, the dot at (cx, baseY): bars 0-3 lit, or all
// dim and crossed out in red (bars < 0).
void drawWifi(nxui::Renderer& ren, float cx, float baseY, int bars, const nxui::Color& text, float op) {
    const bool off = bars < 0;
    const nxui::Color lit = off ? nxui::Color(0.95f, 0.30f, 0.26f, op) : text.withAlpha(0.92f * op);
    const nxui::Color dim = text.withAlpha(0.22f * op);
    ren.drawCircle({cx, baseY - 1.f}, 2.f, off ? dim : lit, 12);
    for (int k = 0; k < 3; ++k) {
        const float r = 5.f + 4.5f * k;
        const nxui::Color col = !off && k < bars ? lit : dim;
        constexpr int kSeg = 6;
        for (int s = 0; s < kSeg; ++s) {
            const float a0 = -2.36f + 1.57f * s / kSeg, a1 = -2.36f + 1.57f * (s + 1) / kSeg;
            ren.drawLine({cx + r * std::cos(a0), baseY + r * std::sin(a0)},
                         {cx + r * std::cos(a1), baseY + r * std::sin(a1)}, col, 2.f);
        }
    }
    if (off)
        ren.drawLine({cx - 8.f, baseY - 14.f}, {cx + 8.f, baseY + 1.f}, lit, 2.2f);
}
} // namespace

BatteryWidget::BatteryWidget() {
    setTag("battery");
    setFocusable(true);
    setActivateOnFirstTouch(true);
    refreshAccessibility();
}

void BatteryWidget::setBatteryStatus(uint32_t percentage, bool charging) {
    if (percentage > 100)
        percentage = 100;
    m_level = static_cast<float>(percentage) / 100.f;
    m_charging = charging;
    m_timer = 0.f;
    refreshAccessibility();
}

void BatteryWidget::setTemperature(int celsius) {
    if (celsius == m_temperature)
        return;
    m_temperature = celsius;
    refreshAccessibility();
}

void BatteryWidget::setNetwork(int bars) {
    if (bars == m_net)
        return;
    m_net = bars;
    refreshAccessibility();
}

void BatteryWidget::refreshAccessibility() {
    auto& i18n = nxui::I18n::instance();
    char buf[64];
    if (m_level < 0.f)
        std::snprintf(buf, sizeof(buf), "%s",
                      i18n.tr("battery.label", "Battery").c_str());
    else
        std::snprintf(buf, sizeof(buf), "%s %d%%",
                      i18n.tr("battery.label", "Battery").c_str(),
                      static_cast<int>(m_level * 100.f + 0.5f));
    std::string label = buf;
    if (m_temperature >= 0)
        label += ", " + std::to_string(m_temperature) + " °C";
    const bool offlineHere = m_net == -1 && m_drawNet;
    if (offlineHere)
        label += ", " + i18n.tr("network.offline", "No connection");
    setAccessibilityLabel(label);
    setAccessibilityRole(i18n.tr("accessibility.roles.button", "button"));
    setAccessibilityHint(offlineHere ? i18n.tr("network.reconnect", "A to reconnect.")
                                     : i18n.tr("battery.hint", "A to open Quick Settings."));
}

void BatteryWidget::onContentUpdate(float dt) {
    if (m_charging)
        m_chargeAnim += dt;
#ifdef SWITCHU_MENU
    // The daemon owns PSM and pushes state changes. Duplicating the query here
    // woke both processes periodically and could race service teardown.
    return;
#else
    m_timer += dt;
    if (m_timer < 1.f && m_level >= 0.f) return;
    m_timer = 0.f;

    u32 charge = 100;
    if (R_SUCCEEDED(psmGetBatteryChargePercentage(&charge))) {
        if (charge > 100)
            charge = 100;
        m_level = charge / 100.f;
    }

    PsmChargerType ct = PsmChargerType_Unconnected;
    if (R_SUCCEEDED(psmGetChargerType(&ct)))
        m_charging = (ct != PsmChargerType_Unconnected);
#endif
}

void BatteryWidget::onContentRender(nxui::Renderer& ren) {
    nxui::Rect cr = contentRect();
    float bw = 46.f, bh = 22.f;
    float boltSlotW = m_charging ? 22.f : 0.f;
    float gap = m_charging ? 8.f : 0.f;
    // Battery body + terminal (+ bolt when charging). Center this group in the pill.
    float groupW = bw + 2.f + 4.8f + gap + boltSlotW;
    float bx = cr.x + (cr.width - groupW) * 0.5f;
    float textH = m_font ? m_font->measure("100%").y * kPercentScale : 14.f;
    float contentH = bh + 6.f + textH;
    float by = cr.y + (cr.height - contentH) * 0.5f;
    float op = m_opacity;

    const bool known = m_level >= 0.f;
    float level = known ? std::clamp(m_level, 0.f, 1.f) : 0.f;

    nxui::Rect body = {bx, by, bw, bh};
    float radius = bh * 0.44f;
    nxui::Color shell = m_textColor.withAlpha(0.20f * op);
    nxui::Color shellTop = nxui::Color::white().withAlpha(0.16f * op);
    nxui::Color shellEdge = m_textColor.withAlpha(0.52f * op);
    nxui::Color terminal = m_textColor.withAlpha(0.38f * op);

    // A pack's battery for this charge shows its own level; a single
    // battery.png replaces only the shell (body + nub), the level filling it.
    using switchu::icons::PackSlot;
    const PackSlot levelSlot = level >= 0.795f ? PackSlot::Battery100
                             : level >= 0.595f ? PackSlot::Battery75
                             : level >= 0.395f ? PackSlot::Battery50
                             : level >= 0.195f ? PackSlot::Battery25 : PackSlot::Battery0;
    const auto* levelGlyph = known ? switchu::icons::packGlyph(levelSlot) : nullptr;
    if (levelGlyph) {
        switchu::icons::drawPackGlyph(ren, *levelGlyph, {body.x, body.y - 7.f, bw + 6.8f, bh + 14.f},
                                      m_textColor.withAlpha(0.92f * op));
    } else if (const auto* g = switchu::icons::packGlyph(PackSlot::Battery)) {
        switchu::icons::drawPackGlyph(ren, *g, {body.x, body.y - 4.f, bw + 6.8f, bh + 8.f},
                                      m_textColor.withAlpha(0.92f * op));
    } else {
        ren.drawRoundedRect(body, shell, radius);
        ren.drawRoundedRect({body.x + 2.f, body.y + 2.f, body.width - 4.f, body.height * 0.42f},
                            shellTop, radius * 0.72f);
        ren.drawRoundedRectOutline(body, shellEdge, radius, 1.35f);
        ren.drawRoundedRect({body.right() + 2.f, body.y + bh * 0.32f, 4.8f, bh * 0.36f},
                            terminal, 2.4f);
    }

    float chargePulse = m_charging ? (0.74f + 0.26f * (0.5f + 0.5f * std::sin(m_chargeAnim * 5.2f))) : 1.f;
    if (known && !levelGlyph) {
        nxui::Color fill = level > 0.20f
            ? nxui::Color(0.32f, 0.93f, 0.52f, op * chargePulse)
            : nxui::Color(0.95f, 0.24f, 0.20f, op);
        if (m_charging && level > 0.20f)
            fill = nxui::Color(0.46f, 0.96f, 0.66f, op * chargePulse);

        nxui::Rect inner = body.shrunk(3.4f);
        float innerW = std::max(0.f, inner.width * level);
        if (innerW > 0.5f) {
            nxui::Rect fillRect = {inner.x, inner.y, innerW, inner.height};
            ren.drawRoundedRect(fillRect, fill, std::min(radius * 0.68f, fillRect.width * 0.5f));
            ren.drawRoundedRect({fillRect.x + 1.4f, fillRect.y + 1.2f,
                                 std::max(0.f, fillRect.width - 2.8f), fillRect.height * 0.34f},
                                nxui::Color::white().withAlpha(0.16f * op * chargePulse),
                                std::min(radius * 0.45f, fillRect.width * 0.45f));
        }
    }

    float groupRight = body.right() + 2.f + 4.8f;
    if (m_charging) {
        float boltPulse = 0.70f + 0.30f * (0.5f + 0.5f * std::sin(m_chargeAnim * 6.8f));
        float boltH = 27.f + 1.6f * boltPulse;
        float boltW = boltH * 0.78f;
        // Sit the bolt just past the terminal nub.
        float boltX = body.right() + 2.f + 4.8f + 4.f + (boltSlotW - boltW) * 0.5f;
        float boltY = by + (bh - boltH) * 0.5f - 0.5f;
        nxui::Rect boltRect = {boltX, boltY, boltW, boltH};
        groupRight = std::max(groupRight, boltRect.right());

        if (const auto* g = switchu::icons::packGlyph(switchu::icons::PackSlot::Charging)) {
            // Square art: centred on the bolt's slot at its height, pulsing as it does.
            const nxui::Rect box{boltRect.x + (boltW - boltH) * 0.5f, boltRect.y, boltH, boltH};
            switchu::icons::drawPackGlyph(ren, *g, box,
                nxui::Color(1.f, 0.86f, 0.18f, op * (0.88f + 0.12f * boltPulse)));
        } else {
            nxui::Color glow = nxui::Color(1.f, 0.74f, 0.12f, 0.18f * op * boltPulse);
            drawLightningBolt(ren, boltRect.expanded(2.8f), glow, glow.withAlpha(0.f), 0.f);

            nxui::Color boltColor = nxui::Color(1.f, 0.86f, 0.18f, op * (0.88f + 0.12f * boltPulse));
            nxui::Color boltEdge = nxui::Color(1.f, 0.64f, 0.08f, op * 0.72f);
            drawLightningBolt(ren, boltRect, boltColor, boltEdge, 1.15f);
            drawLightningBolt(ren, boltRect.shrunk(2.4f),
                              nxui::Color::white().withAlpha(0.12f * op),
                              nxui::Color::white().withAlpha(0.f), 0.f);
        }
    }

    if (m_font) {
        char buf[32];
        const int percent = (int)(level * 100 + 0.5f);
        if (!known)
            std::snprintf(buf, sizeof(buf), "--%%");
        else if (m_temperature >= 0)
            std::snprintf(buf, sizeof(buf), "%d%%  %d°C", percent, m_temperature);
        else
            std::snprintf(buf, sizeof(buf), "%d%%", percent);
        nxui::Vec2 sz = m_font->measure(buf);
        float tx = cr.x + (cr.width - sz.x * kPercentScale) * 0.5f;
        float ty = by + bh + 6.f;
        ren.drawText(buf, {tx, ty}, m_font, m_textColor.withAlpha(op), kPercentScale);
    }

    // Wi-Fi, in the free space left of the battery: its bars, or crossed out
    // in red with no connection (then A reconnects).
    if (m_net != -2 && m_drawNet)
        drawWifi(ren, cr.x + (bx - cr.x) * 0.5f, by + bh * 0.5f + 7.f, m_net, m_textColor, op);

    // Chevron centered in the free space to the right of the battery group.
    {
        const float freeLeft = groupRight + 2.f;
        const float freeRight = cr.right();
        const float cx = (freeLeft + freeRight) * 0.5f;
        const float cy = cr.y + cr.height * 0.5f;
        const nxui::Color chev = m_textColor.withAlpha(0.42f * op);
        ren.drawLine({cx - 3.5f, cy - 5.5f}, {cx + 2.5f, cy}, chev, 1.7f);
        ren.drawLine({cx + 2.5f, cy}, {cx - 3.5f, cy + 5.5f}, chev, 1.7f);
    }
}

nxui::Vec2 BatteryWidget::computeContentSize() const {
    float bw = 46.f, bh = 22.f;
    float iconExtra = 8.f + 22.f;
    float textH = m_font ? m_font->measure("100%").y * kPercentScale : 14.f;
    return {bw + 4.f + iconExtra, bh + 6.f + textH};
}

NetworkWidget::NetworkWidget() {
    setTag("network");
    setFocusable(true);
    setNetwork(-2);
}

void NetworkWidget::setNetwork(int bars) {
    m_net = bars;
    auto& i18n = nxui::I18n::instance();
    std::string label = i18n.tr("settings.tabs.internet", "Internet");
    if (bars == -1)
        label += ", " + i18n.tr("network.offline", "No connection");
    setAccessibilityLabel(label);
    setAccessibilityRole(i18n.tr("accessibility.roles.button", "button"));
    setAccessibilityHint(i18n.tr("network.reconnect", "A to reconnect."));
}

void NetworkWidget::onContentRender(nxui::Renderer& ren) {
    if (m_net == -2)
        return;
    const nxui::Rect r = rect();
    // A pack's Wi-Fi: faded with no connection, crossed out in red as the arcs are.
    if (const auto* g = switchu::icons::packGlyph(switchu::icons::PackSlot::Wifi)) {
        const float side = std::min(r.width, r.height) * 0.62f;
        const nxui::Rect box{r.x + (r.width - side) * 0.5f, r.y + (r.height - side) * 0.5f,
                             side, side};
        const bool off = m_net < 0;
        switchu::icons::drawPackGlyph(ren, *g, box,
                                      m_textColor.withAlpha((off ? 0.35f : 0.92f) * m_opacity),
                                      true);
        if (off)
            ren.drawLine({box.x + side * 0.15f, box.y + side * 0.15f},
                         {box.right() - side * 0.15f, box.bottom() - side * 0.15f},
                         nxui::Color(0.95f, 0.30f, 0.26f, m_opacity), 3.f);
        return;
    }
    // The arcs reach 14 px up from the dot: centre the whole mark.
    drawWifi(ren, r.x + r.width * 0.5f, r.y + r.height * 0.5f + 7.f, m_net, m_textColor, m_opacity);
}
