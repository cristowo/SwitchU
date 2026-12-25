#include "FolderStyleDraw.hpp"
#include "core/FolderStore.hpp"
#include "widgets/FolderPalette.hpp"
#include <nxui/core/Font.hpp>
#include <nxui/core/Renderer.hpp>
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

// Open flat, or closed: its halves and the cards in their slots. Nothing here
// clips: a turned tile cannot.
void drawCardCase(const Plastic& p, const FolderStyleDrawArgs& a, const nxui::Rect& inside, int peekCount) {
    nxui::Renderer& ren = p.ren;
    const float s = p.scale;
    const CaseSlots slots = caseSlots(a.bounds.width / s, a.bounds.height / s,
                                      a.tileColumns >= 2 && a.tileRows >= 2);
    const float hinge = std::max(5.f * s, std::min(inside.width, inside.height) * 0.055f);
    const bool across = !slots.standing && !slots.closed; // one half beside the other
    const int cols = across ? slots.columns / 2 : slots.columns;
    const int rows = slots.standing ? slots.rows / 2 : slots.rows;
    const float halfW = across ? (inside.width - hinge) * 0.5f : inside.width;
    const float halfH = slots.standing ? (inside.height - hinge) * 0.5f
                      : slots.closed ? inside.height - hinge : inside.height;
    // A card is a little taller than wide; what is left over goes between them.
    constexpr float kCardAspect = 1.1f;
    const float least = std::max(2.f * s, std::min(inside.width, inside.height) * 0.022f);
    const float card = std::max(4.f, std::min((halfW - least * (cols + 1)) / cols,
                                              (halfH - least * (rows + 1)) / rows / kCardAspect));
    const float cardH = card * kCardAspect;
    const float gapX = (halfW - card * cols) / (cols + 1), gapY = (halfH - cardH * rows) / (rows + 1);
    const float slotR = std::max(2.f, card * 0.10f), trayR = std::max(4.f * s, a.radius * 0.45f);

    // Between its halves; closed, it is the back of the case, along the top.
    p.hinge(across ? nxui::Rect{inside.x + halfW, inside.y, hinge, inside.height}
                   : nxui::Rect{inside.x, slots.closed ? inside.y : inside.y + halfH, inside.width, hinge},
            std::max(inside.width, inside.height) * 0.11f);

    for (int half = 0; half < (slots.closed ? 1 : 2); ++half) {
        const nxui::Rect tray{inside.x + (across ? half * (halfW + hinge) : 0.f),
                              inside.y + (slots.closed ? hinge : slots.standing ? half * (halfH + hinge) : 0.f),
                              halfW, halfH};
        p.tray(tray, trayR);
        for (int i = 0; i < cols * rows; ++i) {
            const int col = i % cols, row = i / cols;
            const nxui::Rect slot{tray.x + gapX + col * (card + gapX), tray.y + gapY + row * (cardH + gapY),
                                  card, cardH};
            // The games go across the whole case, as in reading.
            const int game = across ? row * slots.columns + half * cols + col : half * cols * rows + i;
            const nxui::Texture* art = game < peekCount ? a.peekCovers[static_cast<std::size_t>(game)] : nullptr;
            if (!art && !a.schematicPlaceholder) {
                p.slot(slot, slotR);
                continue;
            }
            ren.drawRoundedRect({slot.x, slot.y + 1.5f * s, card, cardH}, p.grey(0.f, 0.35f), slotR);
            ren.drawRoundedRect(slot, p.grey(0.19f, 1.f), slotR);
            const float edge = card * 0.07f;
            const nxui::Rect label{slot.x + edge, slot.y + edge, card - edge * 2.f, card - edge * 2.f};
            if (art) ren.drawTextureRounded(art, label, slotR * 0.6f, p.grey(1.f, 1.f));
            else ren.drawRoundedRect(label, schematicGame(game, a.opacity), slotR * 0.6f);
        }
        if (slots.closed) { // seen through the lid, with its raised panel
            ren.drawRoundedRect(tray, p.shade(0.10f, 0.13f), trayR);
            ren.drawRoundedGradient({tray.x, tray.y, tray.width, tray.height * 0.5f},
                                    p.grey(1.f, 0.06f), p.grey(1.f, 0.f), trayR);
        }
    }
}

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
    const bool hasArt = logo || cover || args.schematicPlaceholder || livePeekGrid || peekComposite;
    // Caller sets drawName. Grid always names; single-row with art stays
    // title-pill-only (drawName false). Empty single-row still names.
    // A logo is the folder's name, drawn as art.
    const bool named = args.drawName && args.font && args.title
        && !args.title->empty() && !logo;
    const bool customFolderFace = args.coverIsFolderPoster && cover;
    const bool useCover = hasArt && (
        (style != kFolderStyleClassic && folderShouldShowCover(style, args.showCover))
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

    if (style == kFolderStyleClassic) {
        // A real folder: the back panel with its tab, a couple of sheets of
        // paper peeking out, and the front panel holding the covers and name.
        // Shades come from the folder colour, so every colour stays coherent.
        const float W = shell.width;
        const float H = shell.height;
        const float R = std::max(8.f * s, shellRadius);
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
        const nxui::Color backTop = shade(-0.20f, 1.f);
        const nxui::Color backBottom = shade(-0.34f, 1.f);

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

        // Paper: two sheets, the back one a little greyer and higher.
        const float paperBottom = frontY + R;
        const nxui::Rect sheetBack{shell.x + W * 0.10f, backY + H * 0.022f,
                                   W * 0.74f, paperBottom - (backY + H * 0.022f)};
        const nxui::Rect sheetFront{shell.x + W * 0.16f, backY + H * 0.045f,
                                    W * 0.76f, paperBottom - (backY + H * 0.045f)};
        const float paperR = std::max(2.f, 3.f * s);
        ren.drawRoundedGradient(sheetBack, nxui::Color(0.88f, 0.90f, 0.91f, 0.96f * opacity),
                                nxui::Color(0.78f, 0.80f, 0.82f, 0.96f * opacity), paperR);
        ren.drawRoundedGradient(sheetFront, nxui::Color(0.99f, 0.99f, 0.98f, 0.98f * opacity),
                                nxui::Color(0.90f, 0.91f, 0.92f, 0.98f * opacity), paperR);

        // Front panel, lit from above, with a shadow cast on the paper.
        ren.drawRoundedRect({front.x + R * 0.5f, front.y - 2.5f * s, front.width - R,
                             6.f * s},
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
        if (args.focused)
            drawFocus(ren, shell, shellRadius, accent, s, opacity);
        return;
    }

    if (style == kFolderStyleCase) {
        const Plastic plastic{ren, accent, opacity, args.light, s};
        plastic.plate(shell, shellRadius);
        const float margin = std::max(5.f * s, std::min(shell.width, shell.height) * 0.045f);
        const nxui::Rect host = shell.shrunk(margin);
        // Its name goes under the cards; so does its logo, when it has one.
        const float foot = logo ? std::max(24.f * s, host.height * 0.15f) : namedGutter;
        const nxui::Rect inside{host.x, host.y, host.width, std::max(8.f, host.height - foot)};
        if (customFolderFace)
            drawArtInHost(host, 0.f, logo ? 0.f : foot);
        else
            drawCardCase(plastic, args, inside, peekCount);
        if (logo && !customFolderFace) {
            const float h = foot - margin * 0.6f;
            const float k = std::min(host.width / std::max(1, logo->width()),
                                     h / std::max(1, logo->height()));
            const nxui::Rect at{host.center().x - logo->width() * k * 0.5f,
                                host.bottom() - (h + logo->height() * k) * 0.5f + margin * 0.2f,
                                logo->width() * k, logo->height() * k};
            ren.drawTexture(logo, {at.x, at.y + 1.5f * s, at.width, at.height},
                            nxui::Color(0.f, 0.f, 0.f, 0.40f * opacity));
            ren.drawTexture(logo, at, nxui::Color(args.light, args.light, args.light, opacity));
        } else if (named) {
            drawCoverName(inside.bottom(), host.bottom() + margin * 0.3f, shell.x, shell.width, true);
        }
        plastic.gloss(shell, shellRadius);
        if (args.focused)
            drawFocus(ren, shell, shellRadius, accent, s, opacity);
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
