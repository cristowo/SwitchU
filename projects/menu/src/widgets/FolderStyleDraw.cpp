#include "FolderStyleDraw.hpp"
#include "core/FolderStore.hpp"
#include "settings/ShellRows.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/GlossyIcon.hpp"
#include <nxui/core/Font.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/SolidContour.hpp>
#include <nxui/core/Texture.hpp>
#include <algorithm>
#include <array>
#include <cmath>

namespace switchu::folders {
namespace {

struct ThemeShell {
    nxui::Color fill;
    nxui::Color outline;
    nxui::Color title;
    bool light = false;
};

ThemeShell themeShell(nxui::ThemeMode mode, float opacity) {
    ThemeShell out;
    out.light = mode == nxui::ThemeMode::Light;
    out.fill = out.light
        ? nxui::Color(0.94f, 0.96f, 0.97f, 0.96f * opacity)
        : nxui::Color(0.10f, 0.13f, 0.17f, 0.92f * opacity);
    out.outline = out.light
        ? nxui::Color(0.12f, 0.16f, 0.20f, 0.18f * opacity)
        : nxui::Color::white().withAlpha(0.28f * opacity);
    out.title = out.light
        ? nxui::Color(0.08f, 0.12f, 0.16f, 0.96f * opacity)
        : nxui::Color::white().withAlpha(0.98f * opacity);
    return out;
}

void drawHaloTitle(nxui::Renderer& ren, nxui::Font* font, const std::string& title,
                   const nxui::Vec2& pos, float textScale, float scale, float opacity) {
    const float halo = std::max(1.f, 1.5f * scale);
    const nxui::Color shadow(0.05f, 0.16f, 0.26f, 0.34f * opacity);
    const nxui::Vec2 offsets[8] = {
        {-halo, 0.f}, {halo, 0.f}, {0.f, -halo}, {0.f, halo},
        {-halo, -halo}, {halo, -halo}, {-halo, halo}, {halo, halo}};
    for (const nxui::Vec2& off : offsets)
        ren.drawText(title, {pos.x + off.x, pos.y + off.y}, font, shadow, textScale);
    ren.drawText(title, {pos.x, pos.y + halo * 0.7f}, font,
                 nxui::Color(0.04f, 0.14f, 0.24f, 0.30f * opacity), textScale);
    ren.drawText(title, pos, font, nxui::Color::white().withAlpha(0.98f * opacity), textScale);
}

struct FittedTitle {
    float width = 0.f;
    float height = 0.f;
    float scale = 1.f;
};

FittedTitle measureTitle(nxui::Font* font, const std::string& title, float room,
                         float preferredScale, float minScale) {
    FittedTitle out;
    const nxui::Vec2 measured = font->measure(title);
    out.scale = preferredScale;
    if (measured.x > 0.f)
        out.scale = std::min(out.scale, room / measured.x);
    out.scale = std::max(minScale, out.scale);
    out.width = measured.x * out.scale;
    out.height = measured.y * out.scale;
    return out;
}

void drawEmptyGlyph(nxui::Renderer& ren, const nxui::Rect& shell, const nxui::Color& accent,
                    float opacity) {
    const float cell = std::min(shell.width, shell.height) * 0.16f;
    const float gap = cell * 0.22f;
    const float gridSize = cell * 2.f + gap;
    const float gridX = shell.x + (shell.width - gridSize) * 0.5f;
    const float gridY = shell.y + (shell.height - gridSize) * 0.52f;
    for (int i = 0; i < 4; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const nxui::Rect cellRect{gridX + col * (cell + gap),
                                  gridY + row * (cell + gap), cell, cell};
        ren.drawRoundedRect(cellRect, accent.withAlpha(0.55f * opacity), cell * 0.22f);
    }
}

void drawTopCap(nxui::Renderer& ren, const nxui::Rect& inner, float innerRadius,
                const nxui::Color& accent, float sliceH, float opacity) {
    ren.pushClipRect({inner.x, inner.y, inner.width, sliceH});
    ren.drawRoundedRect(inner, accent.withAlpha(0.78f * opacity), innerRadius);
    ren.popClipRect();
    const float highlightH = std::max(2.f, sliceH * 0.45f);
    ren.pushClipRect({inner.x, inner.y, inner.width, highlightH});
    ren.drawRoundedRect(inner, nxui::Color::white().withAlpha(0.22f * opacity), innerRadius);
    ren.popClipRect();
}

void drawBottomBand(nxui::Renderer& ren, const nxui::Rect& inner, float innerRadius,
                    const nxui::Color& accent, float sliceH, float opacity) {
    const float y = inner.bottom() - sliceH;
    ren.pushClipRect({inner.x, y, inner.width, sliceH});
    ren.drawRoundedRect(inner, accent.withAlpha(0.82f * opacity), innerRadius);
    ren.popClipRect();
    const float highlightH = std::max(2.f, sliceH * 0.40f);
    ren.pushClipRect({inner.x, y, inner.width, highlightH});
    ren.drawRoundedRect(inner, nxui::Color::white().withAlpha(0.18f * opacity), innerRadius);
    ren.popClipRect();
}

void drawFocus(nxui::Renderer& ren, const nxui::Rect& shell, float shellRadius,
               const nxui::Color& accent, float scale, float opacity) {
    ren.drawRoundedRectOutline(shell.expanded(2.f * scale),
                               accent.withAlpha(0.50f * opacity),
                               shellRadius + 2.f * scale, 2.f * scale);
}

void drawCoverPlaceholder(nxui::Renderer& ren, const nxui::Rect& photo,
                          const nxui::Color& accent, float radius, float opacity) {
    ren.drawRoundedRect(photo, nxui::Color(0.08f, 0.10f, 0.13f, 0.88f * opacity), radius);
    ren.drawRoundedRect(photo, accent.withAlpha(0.28f * opacity), radius);
    const nxui::Rect screen = photo.shrunk(photo.width * 0.14f);
    ren.drawRoundedRect(screen, nxui::Color(0.18f, 0.22f, 0.28f, 0.90f * opacity),
                        std::max(4.f, radius * 0.45f));
}

void drawCoverPhoto(nxui::Renderer& ren, const nxui::Rect& photo, float radius,
                    const nxui::Texture* cover, const nxui::Color& accent,
                    float opacity, bool posterAspect) {
    if (!cover) {
        drawCoverPlaceholder(ren, photo, accent, radius, opacity);
        return;
    }
    // Square icons in a tall frame: contain. Near-matching aspects: fill.
    const float texW = static_cast<float>(std::max(1, cover->width()));
    const float texH = static_cast<float>(std::max(1, cover->height()));
    const float texAspect = texW / texH;
    const float photoAspect = photo.width / std::max(1.f, photo.height);
    const bool contain = posterAspect && std::abs(texAspect - photoAspect) > 0.18f;
    if (!contain) {
        ren.drawTextureRounded(cover, photo, radius,
                               nxui::Color::white().withAlpha(opacity));
        return;
    }
    ren.drawRoundedRect(photo, nxui::Color(0.06f, 0.08f, 0.11f, 0.90f * opacity), radius);
    float drawW = photo.width;
    float drawH = drawW / texAspect;
    if (drawH > photo.height) {
        drawH = photo.height;
        drawW = drawH * texAspect;
    }
    const nxui::Rect fitted{
        photo.x + (photo.width - drawW) * 0.5f,
        photo.y + (photo.height - drawH) * 0.5f,
        drawW, drawH};
    ren.drawTextureRounded(cover, fitted, std::max(4.f, radius * 0.7f),
                           nxui::Color::white().withAlpha(opacity));
}

nxui::Rect coverPhotoRect(const nxui::Rect& host, float topPad, float bottomPad,
                          bool posterAspect) {
    const float availH = std::max(18.f, host.height - topPad - bottomPad);
    if (posterAspect) {
        // Inset custom folder poster so style chrome stays visible.
        float photoW = host.width * 0.90f;
        float photoH = photoW * 1.5f;
        if (photoH > availH) {
            photoH = availH;
            photoW = std::min(host.width * 0.90f, photoH / 1.5f);
        }
        photoW = std::max(18.f, photoW);
        photoH = std::max(18.f, photoH);
        return {host.x + (host.width - photoW) * 0.5f, host.y + topPad, photoW, photoH};
    }
    float side = std::min(host.width, host.height) * 0.62f;
    side = std::min(side, availH);
    side = std::max(18.f, side);
    // Center in the art band so 1×1 matches the even margins on peeks.
    return {host.x + (host.width - side) * 0.5f,
            host.y + topPad + (availH - side) * 0.5f, side, side};
}

void drawPeekGrid(nxui::Renderer& ren, const nxui::Rect& host,
                  const std::array<nxui::Texture*, kFolderPeekMax>& peeks,
                  int peekCount, int cols, int rows, const nxui::Color& accent,
                  float scale, float opacity) {
    if (peekCount <= 0 || host.width < 8.f || host.height < 8.f)
        return;
    const int kCols = std::clamp(cols, 1, kFolderPeekMaxColumns);
    const int kRows = std::clamp(rows, 1, kFolderPeekMaxRows);
    const int kCells = std::min(kCols * kRows, kFolderPeekMax);
    const float s = scale;
    // Equal margin on all sides; size cells to the remaining box.
    const float margin = std::max(6.f, std::min(host.width, host.height) * 0.08f);
    const float gap = std::max(3.f, margin * 0.45f);
    const float innerW = std::max(8.f, host.width - margin * 2.f);
    const float innerH = std::max(8.f, host.height - margin * 2.f);
    const float cell = std::min(
        (innerW - gap * static_cast<float>(kCols - 1)) / static_cast<float>(kCols),
        (innerH - gap * static_cast<float>(kRows - 1)) / static_cast<float>(kRows));
    const float gridW = cell * static_cast<float>(kCols)
        + gap * static_cast<float>(kCols - 1);
    const float gridH = cell * static_cast<float>(kRows)
        + gap * static_cast<float>(kRows - 1);
    const float originX = host.x + (host.width - gridW) * 0.5f;
    const float originY = host.y + (host.height - gridH) * 0.5f;
    const float rad = std::max(4.f, cell * 0.16f);
    for (int i = 0; i < kCells; ++i) {
        const int col = i % kCols;
        const int row = i / kCols;
        const nxui::Rect cellRect{
            originX + col * (cell + gap),
            originY + row * (cell + gap),
            cell, cell};
        ren.drawRoundedRect({cellRect.x + 1.2f * s, cellRect.y + 1.6f * s,
                             cellRect.width, cellRect.height},
                            nxui::Color(0.02f, 0.04f, 0.06f, 0.35f * opacity), rad);
        if (i < peekCount) {
            if (const auto* tex = peeks[static_cast<std::size_t>(i)];
                tex && tex->valid()) {
                ren.drawTextureRounded(tex, cellRect, rad,
                                       nxui::Color::white().withAlpha(opacity));
            } else {
                ren.drawRoundedRect(cellRect, accent.withAlpha(0.50f * opacity), rad);
            }
        } else {
            ren.drawRoundedRect(cellRect, accent.withAlpha(0.18f * opacity), rad);
        }
        ren.drawRoundedRectOutline(cellRect,
                                   nxui::Color::white().withAlpha(0.22f * opacity),
                                   rad, 1.15f * s);
    }
}

// A lighter (k > 0) or darker shade of the folder's colour.
nxui::Color shadeOf(const nxui::Color& c, float k, float alpha) {
    const auto ch = [k](float v) { return k >= 0.f ? v + (1.f - v) * k : v * (1.f + k); };
    return nxui::Color(ch(c.r), ch(c.g), ch(c.b), alpha);
}

// The see-through plastic of a card case, and its parts.
struct Plastic {
    nxui::Renderer& ren;
    nxui::Color accent;
    float opacity, light, scale;

    float thin() const { return std::max(1.f, scale); }
    nxui::Color shade(float k, float alpha) const {
        const nxui::Color c = shadeOf(accent, k, alpha * opacity);
        return nxui::Color(c.r * light, c.g * light, c.b * light, c.a);
    }
    nxui::Color grey(float v, float alpha) const {
        return nxui::Color(v * light, v * light, v * light, alpha * opacity);
    }
    void plate(const nxui::Rect& r, float radius) const {
        ren.drawRoundedGradient(r, shade(0.12f, 0.74f), shade(-0.16f, 0.82f), radius);
    }
    // Light on it: along its top half and its rim.
    void gloss(const nxui::Rect& r, float radius) const {
        ren.drawRoundedGradient({r.x, r.y, r.width, r.height * 0.45f}, grey(1.f, 0.14f), grey(1.f, 0.f), radius);
        ren.drawRoundedRectOutline(r, shade(0.50f, 0.80f), radius, std::max(1.f, 1.6f * scale));
    }
    void tray(const nxui::Rect& r, float radius) const {
        ren.drawRoundedRect(r, shade(-0.50f, 0.42f), radius);
        ren.drawRoundedRectOutline(r, shade(0.55f, 0.35f), radius, thin());
    }
    void slot(const nxui::Rect& r, float radius) const {
        ren.drawRoundedRect(r, shade(-0.72f, 0.45f), radius);
        ren.drawRoundedRectOutline(r, shade(0.45f, 0.22f), radius, thin());
    }
    // The hinge, with its two joints of that length.
    void hinge(const nxui::Rect& r, float joint) const {
        const bool lying = r.width > r.height;
        const float thick = std::min(r.width, r.height);
        ren.drawRoundedRect(r.shrunk(thick * 0.2f), shade(0.40f, 0.55f), thick * 0.3f);
        for (const float at : {0.2f, 0.8f}) {
            const nxui::Vec2 mid = lying ? nxui::Vec2{r.x + r.width * at, r.center().y}
                                         : nxui::Vec2{r.center().x, r.y + r.height * at};
            const float w = lying ? joint : thick * 0.6f, h = lying ? thick * 0.6f : joint;
            ren.drawRoundedRect({mid.x - w * 0.5f, mid.y - h * 0.5f, w, h}, shade(-0.35f, 0.75f), thick * 0.3f);
        }
    }
};

float smooth(float from, float to, float t) {
    t = std::clamp((t - from) / (to - from), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// How thick a solid one is, and the lid of the case.
float caseDepth(const nxui::Rect& r) { return std::min(r.width, r.height) * shellDepth(RowShape::Cartridge); }
constexpr float kLidDepth = 0.25f; // of that

// The hinge along its back and the games in their slots. Nothing here clips: a
// turned tile cannot.
void drawCardCase(const Plastic& p, const FolderStyleDrawArgs& a, const nxui::Rect& inside, int peekCount) {
    nxui::Renderer& ren = p.ren;
    const float s = p.scale;
    const float unit = std::min(a.bounds.width / std::max(1, a.tileColumns),
                                a.bounds.height / std::max(1, a.tileRows)) / 170.f;
    const float hinge = std::max(5.f * s, std::min(inside.width, inside.height) * 0.055f);
    const nxui::Rect tray{inside.x, inside.y + hinge, inside.width, inside.height - hinge};
    const CaseGrid grid = caseGrid(peekCount > 0 ? peekCount : a.games, tray.width / unit, tray.height / unit);
    const float card = std::max(4.f, grid.card * unit), cardH = card * kCardAspect;
    const float gapX = (tray.width - card * grid.columns) / (grid.columns + 1);
    const float gapY = (tray.height - cardH * grid.rows) / (grid.rows + 1);
    const float slotR = std::max(2.f, std::min(card * 0.10f, 9.f * unit));

    p.hinge({inside.x, inside.y, inside.width, hinge}, std::max(inside.width, inside.height) * 0.11f);
    p.tray(tray, std::max(4.f * s, a.radius * 0.45f));
    for (int i = 0; i < grid.columns * grid.rows; ++i) {
        const nxui::Rect slot{tray.x + gapX + (i % grid.columns) * (card + gapX),
                              tray.y + gapY + (i / grid.columns) * (cardH + gapY), card, cardH};
        const nxui::Texture* art = i < peekCount ? a.peekCovers[static_cast<std::size_t>(i)] : nullptr;
        const bool stands = !art && a.schematicPlaceholder && i < a.games; // for any game
        const auto shell = i < kFolderPeekMax ? a.shells[static_cast<std::size_t>(i)] : FolderStyleDrawArgs::Shell{};
        const bool inShell = isShell(shell.shape);
        if (inShell || !(art || stands)) p.slot(slot, slotR);
        if (!art && !stands) continue;
        const nxui::Color any = schematicGame(i, a.opacity);
        if (inShell) {
            const nxui::Rect body = settings::shells::shellIn(slot.shrunk(card * 0.05f), shell.shape);
            const float round = GlossyIcon::shellRadius(shell.shape, 20.f, body.width);
            ren.drawRoundedRect({body.x + s, body.y + 2.f * s, body.width, body.height}, p.grey(0.f, 0.35f), round);
            settings::shells::drawShell(ren, body, 0.f, shell.shape, shell.color, any, art, a.opacity);
            continue;
        }
        ren.drawRoundedRect({slot.x, slot.y + 1.5f * s, card, cardH}, p.grey(0.f, 0.35f), slotR);
        ren.drawRoundedRect(slot, p.grey(0.19f, 1.f), slotR);
        const float edge = card * 0.07f;
        const nxui::Rect label{slot.x + edge, slot.y + edge, card - edge * 2.f, card - edge * 2.f};
        if (art) ren.drawTextureRounded(art, label, slotR * 0.6f, p.grey(1.f, 1.f));
        else ren.drawRoundedRect(label, any, slotR * 0.6f);
    }
}

// A logo whole in the middle of `box`, over its own shadow: a white one has to
// be seen on a light colour.
void drawLogo(const Plastic& p, const nxui::Texture* logo, const nxui::Rect& box) {
    const float k = std::min(box.width / std::max(1, logo->width()), box.height / std::max(1, logo->height()));
    const nxui::Vec2 half{logo->width() * k * 0.5f, logo->height() * k * 0.5f};
    const nxui::Rect at{box.center().x - half.x, box.center().y - half.y, half.x * 2.f, half.y * 2.f};
    p.ren.drawTexture(logo, {at.x, at.y + 1.5f * p.scale, at.width, at.height}, p.grey(0.f, 0.40f));
    p.ren.drawTexture(logo, at, p.grey(1.f, 1.f));
}

// The lid over all of it, with the logo of the folder or its name. It opens
// around its top edge, toward the player, and it is gone once it is behind.
void drawLid(Plastic p, const FolderStyleDrawArgs& a, const nxui::Texture* logo) {
    const nxui::Rect& b = a.bounds;
    const float s = p.scale, angle = a.open * 2.f, depth = caseDepth(b) * kLidDepth;
    p.opacity *= 1.f - smooth(0.55f, 1.f, a.open);
    if (p.opacity <= 0.004f) return;
    p.light *= 0.72f + 0.28f * std::cos(angle);
    p.ren.foldTilt(b.y, angle);
    p.ren.setTiltHeight(depth);
    p.ren.drawTiltSides({b, a.radius}, depth, p.shade(-0.25f, 1.f));
    p.ren.drawRoundedGradient(b, p.shade(0.10f, 1.f), p.shade(-0.22f, 1.f), a.radius);
    const float edge = std::min(b.width, b.height) * 0.055f;
    const nxui::Rect panel = b.shrunk(edge);
    const float round = std::max(3.f * s, a.radius - edge * 0.7f);
    p.ren.drawRoundedGradient(panel, p.shade(-0.10f, 1.f), p.shade(-0.30f, 1.f), round);
    p.ren.drawRoundedRectOutline(panel, p.shade(0.35f, 0.5f), round, std::max(1.f, 1.4f * s));
    const float unit = std::min(b.width, b.height) / 170.f;
    const auto part = [&](float x, float y, float width, float height, float shade) {
        p.ren.drawRoundedRect({x - width * unit * 0.5f, y - height * unit * 0.5f, width * unit, height * unit},
                              p.shade(shade, 1.f), 3.f * unit);
    };
    for (const float side : {0.22f, 0.78f}) part(b.x + b.width * side, b.y + 2.5f * unit, 26.f, 7.f, -0.45f); // hinges
    part(b.center().x, b.bottom() - 2.5f * unit, 30.f, 9.f, 0.25f); // clasp
    if (std::cos(angle) > 0.f) { // (inside there is nothing on it)
        const nxui::Rect room = panel.shrunk(std::min(panel.width, panel.height) * 0.10f);
        if (logo) {
            drawLogo(p, logo, room);
        } else if (a.font && a.title && !a.title->empty()) {
            const FittedTitle fit = measureTitle(a.font, *a.title, room.width, 1.1f * s, 0.30f * s);
            drawHaloTitle(p.ren, a.font, *a.title, {room.center().x - fit.width * 0.5f, room.center().y - fit.height * 0.5f},
                          fit.scale, s, p.opacity);
        }
    }
    p.gloss(b, a.radius);
    p.ren.foldTilt(0.f, 0.f);
    p.ren.setTiltHeight(0.f);
}

// The 3D folder: it leans back a little, to be seen from above, and its front
// panel is never quite shut. Its parts, in their tile.
constexpr float kFolderLean = 0.30f;
struct SolidFolder {
    nxui::Tilt tilt;
    nxui::Rect back, front; // the back, without its tab
    float tabHeight, tabWidth, radius, depth, angle;

    SolidFolder(const nxui::Rect& r, float round, const nxui::Vec2& turn, float open)
        : tilt(r.center(), {turn.x, turn.y + kFolderLean}),
          tabHeight(r.height * 0.08f), tabWidth(r.width * 0.40f), radius(round),
          depth(std::min(r.width, r.height) * 0.045f), angle(-(0.26f + 0.44f * open)) {
        back = {r.x, r.y + tabHeight, r.width, r.height - tabHeight};
        front = {r.x, back.y + r.height * 0.075f, r.width, r.bottom() - back.y - r.height * 0.075f};
    }
    nxui::Silhouette backShape() const {
        const float l = back.x, t = back.y, h = tabHeight;
        return {{{l, t - h}, h * 0.85f}, {{l + tabWidth, t - h}, h * 0.6f}, {{l + tabWidth + h * 1.2f, t}},
                {{back.right(), t}, radius}, {{back.right(), back.bottom()}, radius}, {{l, back.bottom()}, radius}};
    }
};

} // namespace

nxui::Color schematicGame(int index, float opacity) {
    // Any game, in no colour in particular: one after another they differ.
    const nxui::Color c = colorForIndex(index * 3 % kFolderColorCount);
    return nxui::Color::lerp(c, nxui::Color(0.35f, 0.36f, 0.40f, 1.f), 0.45f).withAlpha(opacity);
}

void drawOpenCase(nxui::Renderer& ren, const OpenCase& plan, const nxui::Rect& bounds, float radius,
                  const nxui::Color& accent, float opacity) {
    const nxui::Rect &full = plan.full, &cells = plan.cells;
    if (full.width <= 0.f || full.height <= 0.f || bounds.width <= 1.f || bounds.height <= 1.f)
        return;
    const float kx = bounds.width / full.width, ky = bounds.height / full.height;
    const Plastic plastic{ren, accent, opacity, 1.f, 1.f};
    const auto now = [&](const nxui::Rect& r) {
        return nxui::Rect{bounds.x + (r.x - full.x) * kx, bounds.y + (r.y - full.y) * ky,
                          r.width * kx, r.height * ky};
    };
    const float trayR = radius * 0.6f * std::min(kx, ky);
    // Its halves part between two columns, or between two rows; with neither in
    // the middle it is one half, its hinge and its clasps at the sides.
    const float edge = std::min(8.f, (cells.y - full.y) * 0.5f);
    const nxui::Rect in = full.shrunk(edge);
    const float padX = plan.columns > 1
        ? (cells.width - plan.cellWidth * plan.columns) / (plan.columns - 1) : 0.f;
    const float padY = plan.rows > 1
        ? (cells.height - plan.cellHeight * plan.rows) / (plan.rows - 1) : 0.f;
    const float joint = std::max(full.width, full.height) * 0.07f * std::min(kx, ky);

    plastic.plate(bounds, radius);
    if (plan.columns > 0 && plan.columns % 2 == 0) {
        const float gap = padX * 0.56f, w = (in.width - gap) * 0.5f;
        plastic.tray(now({in.x, in.y, w, in.height}), trayR);
        plastic.tray(now({in.right() - w, in.y, w, in.height}), trayR);
        plastic.hinge(now({in.x + w, in.y, gap, in.height}), joint);
    } else if (plan.columns > 0 && plan.rows % 2 == 0) {
        const float gap = padY * 0.56f, h = (in.height - gap) * 0.5f;
        plastic.tray(now({in.x, in.y, in.width, h}), trayR);
        plastic.tray(now({in.x, in.bottom() - h, in.width, h}), trayR);
        plastic.hinge(now({in.x, in.y + h, in.width, gap}), joint);
    } else {
        constexpr float kSide = 11.f;
        const nxui::Rect body{full.x + kSide, in.y, full.width - kSide * 2.f, in.height};
        plastic.tray(now(body), trayR);
        plastic.hinge(now({full.x + 1.f, in.y, kSide - 1.f, in.height}), joint);
        plastic.hinge(now({full.right() - kSide, in.y, kSide - 1.f, in.height}), joint);
    }
    for (int i = 0; i < plan.columns * plan.rows; ++i)
        plastic.slot(now(nxui::Rect{cells.x + (i % plan.columns) * (plan.cellWidth + padX),
                                    cells.y + (i / plan.columns) * (plan.cellHeight + padY),
                                    plan.cellWidth, plan.cellHeight}.expanded(2.f)),
                     (plan.cellRadius + 2.f) * std::min(kx, ky));
    plastic.gloss(bounds, radius);
}

nxui::Silhouette solidFolderOutline(int style, const nxui::Rect& bounds, float radius, const nxui::Vec2& turn,
                                    float open) {
    if (style == kFolderStyleCase) {
        if (std::abs(turn.x) + std::abs(turn.y) <= 0.001f) return {};
        return nxui::solidContour({bounds.center(), turn}, {bounds, radius}, caseDepth(bounds));
    }
    const SolidFolder parts(bounds, radius, turn, open);
    const nxui::Plate plates[] = {{parts.backShape(), 0.f, parts.depth},
                                  {{parts.front, radius}, parts.depth, parts.depth, bounds.bottom(), parts.angle}};
    return nxui::solidContour(parts.tilt, plates, 2);
}

void drawFolderStyle(const FolderStyleDrawArgs& args) {
    if (!args.renderer)
        return;

    nxui::Renderer& ren = *args.renderer;
    const nxui::Rect& shell = args.bounds;
    const float s = std::max(0.35f, args.scale);
    const float opacity = args.opacity;
    const nxui::Color& accent = args.accent;
    const float shellRadius = args.radius;
    const nxui::Rect inner = shell.shrunk(1.f * s);
    const float innerRadius = std::max(8.f, shellRadius - 1.f * s);
    const bool poster = args.posterAspect;
    const float sliceH = std::max(4.f, shell.height * 0.09f);
    const ThemeShell theme = themeShell(args.themeMode, opacity);
    const int style = std::clamp(args.styleIndex, 0, kFolderStyleCount - 1);
    const nxui::Texture* cover = (args.cover && args.cover->valid()) ? args.cover : nullptr;
    const bool peekComposite = args.coverIsPeekComposite && cover;
    const nxui::Texture* logo = (args.logo && args.logo->valid()) ? args.logo : nullptr;
    int peekCount = std::clamp(args.peekCoverCount, 0, kFolderPeekMax);
    for (int i = 0; i < peekCount; ++i) {
        if (!args.peekCovers[static_cast<std::size_t>(i)]
            || !args.peekCovers[static_cast<std::size_t>(i)]->valid()) {
            peekCount = i;
            break;
        }
    }
    const int peekCols = std::clamp(args.peekColumns, 1, kFolderPeekMaxColumns);
    const int peekRows = std::clamp(args.peekRows, 1, kFolderPeekMaxRows);
    const bool livePeekGrid = peekCount > 0;
    const bool solid = style == kFolderStyle3d;
    const bool hasArt = logo || cover || args.schematicPlaceholder || livePeekGrid || peekComposite;
    // Caller sets drawName. Grid always names; single-row with art stays
    // title-pill-only (drawName false). Empty single-row still names.
    // A logo is the folder's name, drawn as art.
    const bool named = args.drawName && args.font && args.title
        && !args.title->empty() && !logo;
    const bool customFolderFace = args.coverIsFolderPoster && cover;
    const bool useCover = hasArt && (
        folderShouldShowCover(style, args.showCover)
        || (poster && (cover || livePeekGrid || peekComposite))
        || livePeekGrid
        || customFolderFace
        || logo);
    // Poster tiles are ~2× taller than grid icons — use a larger preferred
    // scale (still width-clamped) so empty single-row folders read clearly.
    const float namePref = poster ? 1.48f : 0.92f;
    const float nameMin = poster ? 0.55f : 0.40f;

    auto drawCenteredName = [&](bool halo, float preferred, float minScale, float yBias) {
        if (!named)
            return;
        const FittedTitle fit = measureTitle(args.font, *args.title,
                                             std::max(8.f, shell.width - 18.f * s),
                                             preferred * s, minScale * s);
        const nxui::Vec2 pos{shell.x + (shell.width - fit.width) * 0.5f,
                             shell.y + (shell.height - fit.height) * yBias};
        if (halo)
            drawHaloTitle(ren, args.font, *args.title, pos, fit.scale, s, opacity);
        else
            ren.drawText(*args.title, pos, args.font, theme.title, fit.scale);
    };

    // Compact on 1×1 / 2×1; larger on 2×2 / 4×2 / 2×3.
    const int tileCols = std::max(1, args.tileColumns);
    const int tileRows = std::max(1, args.tileRows);
    const bool largeTitle =
        (tileCols == 2 && tileRows == 2)
        || (tileCols == 4 && tileRows == 2)
        || (tileCols == 2 && tileRows == 3);
    const float coverNamePref = largeTitle ? 0.92f : 0.78f;
    const float coverNameMin = largeTitle ? 0.48f : 0.38f;
    FittedTitle coverNameFit{};
    if (named) {
        coverNameFit = measureTitle(args.font, *args.title,
                                    std::max(8.f, shell.width - 16.f * s),
                                    coverNamePref * s, coverNameMin * s);
    }
    const float namedGutter = named
        ? std::max(20.f * s, coverNameFit.height + 10.f * s)
        : 0.f;

    // Center in the full gap from visual art bottom → name-band bottom.
    auto drawCoverName = [&](float gutterTop, float gutterBottom,
                             float hostX, float hostWidth, bool halo) {
        if (!named)
            return;
        const FittedTitle fit = measureTitle(args.font, *args.title,
                                             std::max(8.f, hostWidth - 16.f * s),
                                             coverNamePref * s, coverNameMin * s);
        const float gutterH = std::max(fit.height, gutterBottom - gutterTop);
        // Slight optical lift — measure boxes sit a hair low vs glyphs.
        const float nameY = gutterTop + (gutterH - fit.height) * 0.5f - 1.f * s;
        const nxui::Vec2 pos{hostX + (hostWidth - fit.width) * 0.5f, nameY};
        if (halo)
            drawHaloTitle(ren, args.font, *args.title, pos, fit.scale, s, opacity);
        else
            ren.drawText(*args.title, pos, args.font, theme.title, fit.scale);
    };

    // Returns the visual bottom of drawn art (for title centering in the gap).
    auto drawArtInHost = [&](const nxui::Rect& host, float topPad,
                             float bottomPad) -> float {
        const float bandBottom =
            host.y + topPad + std::max(18.f, host.height - topPad - bottomPad);
        if (logo) {
            // Contain-fit, centred, with a soft drop so white logos still
            // read on light folder colours.
            const float pad = std::max(4.f, std::min(host.width, host.height) * 0.08f);
            const nxui::Rect area{host.x + pad, host.y + topPad + pad,
                                  std::max(8.f, host.width - pad * 2.f),
                                  std::max(8.f, host.height - topPad - bottomPad - pad * 2.f)};
            const float k = std::min(area.width / std::max(1, logo->width()),
                                     area.height / std::max(1, logo->height()));
            const float w = logo->width() * k, h = logo->height() * k;
            const nxui::Rect r{area.x + (area.width - w) * 0.5f,
                               area.y + (area.height - h) * 0.5f, w, h};
            ren.drawTexture(logo, {r.x, r.y + 2.f * s, w, h},
                            nxui::Color(0.f, 0.f, 0.f, 0.35f * opacity));
            ren.drawTexture(logo, r, nxui::Color::white().withAlpha(opacity));
            return r.bottom();
        }
        if (args.coverIsFolderPoster && cover) {
            if (poster) {
                // Single-row / tall 2×3: inset 2:3 poster inside folder chrome.
                const nxui::Rect photo = coverPhotoRect(host, topPad, bottomPad, true);
                drawCoverPhoto(ren, photo, std::max(6.f, photo.width * 0.12f),
                               cover, accent, opacity, true);
                return photo.bottom();
            }
            if (tileCols == tileRows) {
                // Square tiles (1×1 / 2×2): centered square face, even margins.
                const nxui::Rect photo = coverPhotoRect(host, topPad, bottomPad, false);
                drawCoverPhoto(ren, photo, std::max(6.f, photo.width * 0.16f),
                               cover, accent, opacity, false);
                return photo.bottom();
            }
            // Wide grid (2×1 / 4×2): landscape art fills the content band.
            const float side = std::max(4.f, 6.f * s);
            const nxui::Rect content{
                host.x + side,
                host.y + topPad,
                std::max(8.f, host.width - side * 2.f),
                std::max(18.f, host.height - topPad - bottomPad)};
            const float rad = std::max(6.f,
                std::min(content.width, content.height) * 0.08f);
            drawCoverPhoto(ren, content, rad, cover, accent, opacity, false);
            return content.bottom();
        }
        if (poster && peekComposite) {
            const float side = std::max(4.f, 6.f * s);
            const nxui::Rect content{
                host.x + side,
                host.y + topPad,
                std::max(8.f, host.width - side * 2.f),
                std::max(18.f, host.height - topPad - bottomPad)};
            const float rad = std::max(6.f, std::min(content.width, content.height) * 0.06f);
            ren.drawTextureRounded(cover, content, rad,
                                   nxui::Color::white().withAlpha(opacity));
            return content.bottom();
        }
        if (livePeekGrid) {
            const float side = std::max(4.f, 6.f * s);
            const nxui::Rect content{
                host.x + side,
                host.y + topPad,
                std::max(8.f, host.width - side * 2.f),
                std::max(18.f, host.height - topPad - bottomPad)};
            // Match drawPeekGrid: equal margin, then centered cell mosaic.
            const float margin =
                std::max(6.f, std::min(content.width, content.height) * 0.08f);
            const float gap = std::max(3.f, margin * 0.45f);
            const float innerW = std::max(8.f, content.width - margin * 2.f);
            const float innerH = std::max(8.f, content.height - margin * 2.f);
            const float cell = std::min(
                (innerW - gap * static_cast<float>(peekCols - 1))
                    / static_cast<float>(peekCols),
                (innerH - gap * static_cast<float>(peekRows - 1))
                    / static_cast<float>(peekRows));
            const float gridH = cell * static_cast<float>(peekRows)
                + gap * static_cast<float>(peekRows - 1);
            const float originY = content.y + (content.height - gridH) * 0.5f;
            drawPeekGrid(ren, content, args.peekCovers, peekCount, peekCols, peekRows,
                         accent, s, opacity);
            return originY + gridH;
        }
        if (cover || args.schematicPlaceholder) {
            const nxui::Rect photo = coverPhotoRect(host, topPad, bottomPad, poster);
            drawCoverPhoto(ren, photo, std::max(6.f, photo.width * 0.16f),
                           cover, accent, opacity, poster);
            return photo.bottom();
        }
        return bandBottom;
    };

    if (folderStyleHasPanel(style)) {
        // A real folder: the back panel with its tab, a couple of sheets of
        // paper peeking out, and the front panel holding the covers and name.
        // Shades come from the folder colour, so every colour stays coherent.
        // In 3D they are plates: the front one folds out around its foot.
        const float W = shell.width;
        const float H = shell.height;
        const float R = std::max(solid ? 0.f : 8.f * s, shellRadius);
        auto shade = [&](float k, float alpha) {
            // k > 0 lightens towards white, k < 0 darkens.
            auto ch = [k](float c) { return k >= 0.f ? c + (1.f - c) * k : c * (1.f + k); };
            return nxui::Color(ch(accent.r), ch(accent.g), ch(accent.b), alpha * opacity);
        };
        const float tabH = std::max(6.f * s, H * 0.08f);
        const float tabW = W * 0.40f;
        const float tabR = std::max(4.f * s, tabH * 0.85f);
        const float backY = shell.y + tabH;
        const float frontY = backY + H * 0.075f;
        const nxui::Rect back{shell.x, backY, W, shell.bottom() - backY};
        const nxui::Rect front{shell.x, frontY, W, shell.bottom() - frontY};
        const nxui::Color backTop = shade(solid ? -0.32f : -0.20f, 1.f);
        const nxui::Color backBottom = shade(solid ? -0.48f : -0.34f, 1.f);

        const SolidFolder parts(shell, R, args.turn, args.open);
        if (solid) {
            const nxui::Silhouette shape = parts.backShape();
            const nxui::Color shadow(0.f, 0.f, 0.f, 0.10f * opacity);
            ren.beginTilt(parts.tilt);
            ren.setTiltHeight(-parts.depth * 2.f);
            ren.drawRoundedRect(back.expanded(2.f * s), shadow, R + 2.f * s);
            ren.drawRoundedRect({back.x, back.y + 5.f * s, back.width, back.height}, shadow, R);
            ren.setTiltHeight(0.f);
            ren.drawTiltSides(shape, parts.depth, backBottom);
            ren.drawSilhouette(shape, backTop, backBottom);
        } else {
        // Soft contact shadow, so the folder sits on the wallpaper.
        ren.drawRoundedRect({back.x - 1.f * s, back.y + 2.f * s, back.width + 2.f * s,
                             back.height + 2.f * s},
                            nxui::Color(0.f, 0.f, 0.f, 0.08f * opacity), R + 1.f * s);
        ren.drawRoundedRect({back.x + 1.f * s, back.y + 3.5f * s, back.width - 2.f * s,
                             back.height - 1.f * s},
                            nxui::Color(0.f, 0.f, 0.f, 0.16f * opacity), R);

        // Back panel: tab with a rounded shoulder easing into the body.
        ren.drawRoundedRect({shell.x, shell.y, tabW, tabH + R}, backTop, tabR);
        ren.drawRoundedRect({shell.x, shell.y + tabH * 0.45f, tabW + tabH * 1.2f,
                             tabH * 0.55f + R},
                            backTop, tabH * 0.55f);
        ren.drawRoundedGradient(back, backTop, backBottom, R);
        ren.drawRoundedRect({shell.x + tabR, shell.y + 1.2f * s, tabW - tabR * 2.f,
                             std::max(1.2f, 1.3f * s)},
                            nxui::Color::white().withAlpha(0.22f * opacity), 1.f * s);
        }

        // Paper: two sheets, the back one a little greyer and higher.
        const float paperBottom = solid ? shell.bottom() - R : frontY + R;
        const auto unfold = [&](float part, float z) { // how far it follows the front panel
            if (!solid) return;
            ren.foldTilt(shell.bottom(), parts.angle * part);
            ren.setTiltHeight(z);
        };
        const nxui::Rect sheetBack{shell.x + W * 0.10f, backY + H * 0.022f,
                                   W * 0.74f, paperBottom - (backY + H * 0.022f)};
        const nxui::Rect sheetFront{shell.x + W * 0.16f, backY + H * 0.045f,
                                    W * 0.76f, paperBottom - (backY + H * 0.045f)};
        const float paperR = std::max(2.f, 3.f * s);
        unfold(0.12f, 1.f);
        ren.drawRoundedGradient(sheetBack, nxui::Color(0.88f, 0.90f, 0.91f, 0.96f * opacity),
                                nxui::Color(0.78f, 0.80f, 0.82f, 0.96f * opacity), paperR);
        unfold(0.30f, 2.f);
        ren.drawRoundedGradient(sheetFront, nxui::Color(0.99f, 0.99f, 0.98f, 0.98f * opacity),
                                nxui::Color(0.90f, 0.91f, 0.92f, 0.98f * opacity), paperR);

        // Front panel, lit from above, with a shadow cast on the paper.
        unfold(1.f, parts.depth);
        if (solid) ren.drawTiltSides({front, R}, parts.depth, shade(-0.12f, 1.f));
        else ren.drawRoundedRect({front.x + R * 0.5f, front.y - 2.5f * s, front.width - R, 6.f * s},
                                 nxui::Color(0.f, 0.f, 0.f, 0.18f * opacity), 3.f * s);
        ren.drawRoundedGradient(front, shade(0.12f, 1.f), shade(-0.08f, 1.f), R);
        ren.drawRoundedRect({front.x + R * 0.6f, front.y + 1.2f * s, front.width - R * 1.2f,
                             std::max(1.5f, 1.6f * s)},
                            nxui::Color::white().withAlpha(0.42f * opacity), 1.f * s);
        ren.drawRoundedRectOutline(front, nxui::Color::white().withAlpha(0.10f * opacity),
                                   R, std::max(1.f, 1.f * s));

        // Content: the covers (or the folder's own art) above the name.
        const float margin = std::max(5.f * s, std::min(W, front.height) * 0.06f);
        const nxui::Rect host = front.shrunk(margin);
        const float bottomPad = named ? namedGutter : 0.f;
        const nxui::Rect art{host.x, host.y, host.width,
                             std::max(8.f, host.height - bottomPad)};
        float visualBottom = art.bottom();
        const bool singleFace = logo || (cover && (args.coverIsFolderPoster || peekComposite ||
                                                   !livePeekGrid));
        if (singleFace) {
            visualBottom = drawArtInHost(host, 0.f, bottomPad);
        } else {
            const float gap = std::max(2.5f * s, std::min(art.width, art.height) * 0.045f);
            const float cell = std::max(4.f, std::min(
                (art.width - gap * static_cast<float>(peekCols - 1)) / static_cast<float>(peekCols),
                (art.height - gap * static_cast<float>(peekRows - 1)) / static_cast<float>(peekRows)));
            const float gridW = cell * peekCols + gap * (peekCols - 1);
            const float gridH = cell * peekRows + gap * (peekRows - 1);
            const float x0 = art.x + (art.width - gridW) * 0.5f;
            const float y0 = art.y + (art.height - gridH) * 0.5f;
            const float cr = std::max(3.f, cell * 0.16f);
            for (int i = 0; i < std::min(peekCols * peekRows, kFolderPeekMax); ++i) {
                const nxui::Rect c{x0 + (i % peekCols) * (cell + gap),
                                   y0 + (i / peekCols) * (cell + gap), cell, cell};
                const nxui::Texture* tex = i < peekCount
                    ? args.peekCovers[static_cast<std::size_t>(i)] : nullptr;
                if (tex && tex->valid()) {
                    ren.drawRoundedRect({c.x, c.y + 1.5f * s, c.width, c.height},
                                        nxui::Color(0.f, 0.f, 0.f, 0.26f * opacity), cr);
                    ren.drawTextureRounded(tex, c, cr, nxui::Color::white().withAlpha(opacity));
                    ren.drawRoundedRectOutline(c, nxui::Color::white().withAlpha(0.18f * opacity),
                                               cr, std::max(1.f, 1.f * s));
                } else {
                    // An empty slot reads as a shallow well in the panel.
                    ren.drawRoundedGradient(c, shade(-0.30f, 0.55f), shade(-0.16f, 0.40f), cr);
                    ren.drawRoundedRectOutline(c, nxui::Color::white().withAlpha(0.10f * opacity),
                                               cr, std::max(1.f, 1.f * s));
                }
            }
            visualBottom = y0 + gridH;
        }
        if (named)
            drawCoverName(visualBottom, host.bottom(), shell.x, W, true);
        if (solid) ren.endTilt();
        else if (args.focused)
            drawFocus(ren, shell, shellRadius, accent, s, opacity);
        return;
    }

    if (style == kFolderStyleCase) {
        const float open = std::clamp(args.open, 0.f, 1.f);
        const Plastic plastic{ren, accent, opacity, 1.f - 0.3f * std::abs(std::sin(args.turn.x)), s};
        ren.beginTilt({shell.center(), args.turn});
        ren.drawTiltSides({shell, shellRadius}, caseDepth(shell), plastic.shade(0.f, 1.f));
        ren.drawRoundedRect({shell.x + 1.f, shell.y + 6.f, shell.width, shell.height},
                            nxui::Color(0.02f, 0.04f, 0.06f, 0.20f * opacity), shellRadius + 1.f);
        if (open > 0.f) { // (shut, its lid covers all of it)
            plastic.plate(shell, shellRadius);
            const float margin = std::max(5.f * s, std::min(shell.width, shell.height) * 0.045f);
            const nxui::Rect host = shell.shrunk(margin);
            // Its name goes under the cards; so does its logo, when it has one.
            const float foot = logo ? std::max(24.f * s, host.height * 0.15f) : namedGutter;
            const nxui::Rect inside{host.x, host.y, host.width, std::max(8.f, host.height - foot)};
            drawCardCase(plastic, args, inside, peekCount);
            if (logo)
                drawLogo(plastic, logo, {host.x, inside.bottom() + margin * 0.8f, host.width, foot - margin * 0.6f});
            else if (named)
                drawCoverName(inside.bottom(), host.bottom() + margin * 0.3f, shell.x, shell.width, true);
            plastic.gloss(shell, shellRadius);
        }
        drawLid(plastic, args, logo);
        ren.endTilt();
        return;
    }

    if (style == kFolderStyleManila) {
        const float tabW = std::max(18.f, shell.width * 0.28f);
        const nxui::Rect flap{shell.x + 8.f * s, shell.y,
                              shell.width - 16.f * s, shell.height * 0.30f};
        const nxui::Rect tab{shell.right() - 10.f * s - tabW, shell.y,
                             tabW, shell.height * 0.20f};
        const nxui::Rect body{shell.x, shell.y + shell.height * 0.12f,
                              shell.width, shell.height * 0.88f};
        const float bodyRadius = std::max(10.f, shellRadius * 0.92f);
        ren.drawRoundedRect(flap, accent.withAlpha(0.42f * opacity), 8.f * s);
        ren.drawRoundedRect(tab, accent.withAlpha(0.92f * opacity), 6.f * s);
        ren.drawRoundedRect(body, theme.fill, bodyRadius);
        ren.drawRoundedRect(body, accent.withAlpha((theme.light ? 0.08f : 0.12f) * opacity),
                            bodyRadius);
        ren.drawRoundedRectOutline(body.shrunk(1.f * s), theme.outline,
                                   std::max(8.f, bodyRadius - 1.f * s), 1.5f * s);
        if (useCover) {
            const nxui::Rect host = body.shrunk(6.f * s);
            const float topPad = 4.f * s;
            const float bottomPad = named ? namedGutter : 8.f * s;
            const float visualBottom = drawArtInHost(host, topPad, bottomPad);
            if (named) {
                const float nameBottom =
                    host.y + topPad
                    + std::max(18.f, host.height - topPad - bottomPad) + namedGutter;
                drawCoverName(visualBottom, nameBottom, body.x, body.width, true);
            }
        } else if (named) {
            const FittedTitle fit = measureTitle(args.font, *args.title,
                                                 std::max(8.f, body.width - 18.f * s),
                                                 namePref * s, nameMin * s);
            const nxui::Vec2 pos{body.x + (body.width - fit.width) * 0.5f,
                                 body.y + (body.height - fit.height) * 0.52f};
            ren.drawText(*args.title, pos, args.font, theme.title, fit.scale);
        } else if (!args.schematicPlaceholder) {
            drawEmptyGlyph(ren, body, accent, opacity);
        }
        if (args.focused)
            drawFocus(ren, shell, shellRadius, accent, s, opacity);
        return;
    }

    ren.drawRoundedRect(shell, theme.fill, shellRadius);
    ren.drawRoundedRect(shell, accent.withAlpha((theme.light ? 0.10f : 0.14f) * opacity),
                        shellRadius);

    if (style == kFolderStyleSimple)
        drawTopCap(ren, inner, innerRadius, accent, sliceH, opacity);
    else if (style == kFolderStyleTab) {
        const float tabW = std::max(14.f, inner.width * 0.34f);
        const float tabH = std::max(6.f, inner.height * 0.12f);
        ren.pushClipRect({inner.x, inner.y, tabW, tabH});
        ren.drawRoundedRect(inner, accent.withAlpha(0.82f * opacity), innerRadius);
        ren.popClipRect();
        const float highlightH = std::max(2.f, tabH * 0.40f);
        ren.pushClipRect({inner.x, inner.y, tabW, highlightH});
        ren.drawRoundedRect(inner, nxui::Color::white().withAlpha(0.22f * opacity), innerRadius);
        ren.popClipRect();
    } else if (style == kFolderStyleLabel)
        drawBottomBand(ren, inner, innerRadius, accent, sliceH, opacity);
    else if (style == kFolderStyleRing)
        ren.drawRoundedRectOutline(inner, accent.withAlpha(0.90f * opacity),
                                   innerRadius, std::max(2.5f, 3.6f * s));

    if (style != kFolderStyleRing)
        ren.drawRoundedRectOutline(inner, theme.outline, innerRadius, 1.5f * s);

    if (useCover) {
        const float topPad = (style == kFolderStyleSimple || style == kFolderStyleTab)
            ? sliceH + 6.f * s : 6.f * s;
        const float bottomPad = style == kFolderStyleLabel
            ? sliceH + (named ? namedGutter : 8.f * s)
            : (named ? namedGutter : 8.f * s);
        const float visualBottom = drawArtInHost(inner, topPad, bottomPad);
        if (named) {
            // Center in the full gap from art → name-band bottom (above Label accent).
            const float nameBottom =
                inner.y + topPad
                + std::max(18.f, inner.height - topPad - bottomPad) + namedGutter;
            drawCoverName(visualBottom, nameBottom, shell.x, shell.width, true);
        }
        if (args.focused)
            drawFocus(ren, shell, shellRadius, accent, s, opacity);
        return;
    }

    if (style == kFolderStyleLabel && named) {
        const FittedTitle fit = measureTitle(args.font, *args.title,
                                             std::max(8.f, shell.width - 18.f * s),
                                             namePref * s, nameMin * s);
        const float nameY = shell.y + (shell.height - sliceH - fit.height) * 0.50f;
        const nxui::Vec2 pos{shell.x + (shell.width - fit.width) * 0.5f, nameY};
        ren.drawText(*args.title, pos, args.font, theme.title, fit.scale);
    } else if (named) {
        drawCenteredName(false, namePref, nameMin, 0.52f);
    } else if (!args.schematicPlaceholder &&
               (style == kFolderStyleSimple || style == kFolderStyleMinimal ||
                style == kFolderStyleTab || style == kFolderStyleRing)) {
        drawEmptyGlyph(ren, shell, accent, opacity);
    }

    if (args.focused)
        drawFocus(ren, shell, shellRadius, accent, s, opacity);
}

} // namespace switchu::folders
