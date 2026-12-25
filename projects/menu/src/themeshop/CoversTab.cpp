#include "ThemeShopTabBuilders.hpp"
#include "settings/ShellRows.hpp"
#include "settings/tabs/TabBuilders.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/FolderStyleDraw.hpp"
#include "widgets/GlossyIcon.hpp"
#include "widgets/ThemeTone.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace {
// The top of HOME in small, with the side buttons where they would go.
void drawStripPreview(nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme,
                      float opacity, const switchu::sidebar::StripSetup& s, RowShape shape) {
    namespace sb = switchu::sidebar;
    constexpr float kShownH = 330.f; // down to the first half of the games
    const float k = std::min(area.width / s.canvasW, area.height / kShownH);
    const float ox = area.x + (area.width - s.canvasW * k) * 0.5f;
    const auto box = [&](float x, float y, float w, float h, const nxui::Color& color) {
        ren.drawRoundedRect({ox + x * k, area.y + y * k, w * k, h * k}, color, 14.f * k);
    };
    const auto grey = theme.textSecondary.withAlpha(0.38f * opacity);
    const auto tile = theme.textSecondary.withAlpha(0.16f * opacity);
    const auto accent = theme.cursorNormal.withAlpha(0.9f * opacity);
    box(0.f, 0.f, s.canvasW, kShownH, theme.panelBorder.withAlpha(0.16f * opacity));

    const auto place = sb::placeStrip(s);
    const float inner = place.barEdge + sb::kBarTile + place.barGap;
    for (const float x : {place.barEdge, inner, s.canvasW - inner - sb::kBarTile,
                          s.canvasW - place.barEdge - sb::kBarTile})
        box(x, sb::kBarMargin, sb::kBarTile, sb::kBarTile, grey);
    if (s.rotateButton)
        box(s.clockX(), sb::kBarMargin, sb::kBarTile, sb::kBarTile, grey);
    box(s.clockEnd() - sb::kBarClockW, sb::kBarMargin, sb::kBarClockW, sb::kBarTile, grey);

    const float mid = s.canvasW * 0.5f;
    // The games, cut by the edge of the preview.
    const RowTile game = rowTile(shape);
    const float focusW = game.width * game.scaleFocus, sideW = game.width * game.scaleNear;
    box(mid - focusW * 0.5f, 196.f, focusW, kShownH - 196.f, tile);
    for (float x = game.stepFocus; x - sideW * 0.5f < mid; x += game.stepSide) {
        const float left = x - sideW * 0.5f, shown = std::min(sideW, mid - left);
        box(mid + left, 222.f, shown, kShownH - 222.f, tile);
        box(mid - left - shown, 222.f, shown, kShownH - 222.f, tile);
    }

    for (int i = 0; i < s.left; ++i)
        box(place.leftX + i * (place.size + place.gap), place.y, place.size, place.size, accent);
    for (int i = 0; i < s.right; ++i)
        box(place.rightX + i * (place.size + place.gap), place.y, place.size, place.size, accent);
}

// The one-row view with covers of that shape, all to the same scale, and its
// shells in the colour chosen for them.
void drawRowCard(nxui::Renderer& ren, const nxui::Rect& area, RowShape shape, int color, bool on,
                 const nxui::Theme& theme, float opacity) {
    const bool shells = isShell(shape);
    const RowTile t = rowTile(shape);
    // The tallest cover fits; shells come closer, only the first ones beside it.
    const float kW = shells ? std::max(800.f, (t.stepFocus + t.width * t.scaleNear * 0.5f) * 2.f + 24.f) : 1280.f;
    constexpr float kH = 470.f;
    const float k = std::min(area.width / kW, area.height / kH);
    const nxui::Vec2 mid = area.center();
    const auto grey = theme.textSecondary.withAlpha(0.26f * opacity);
    const auto focused = on ? theme.cursorNormal.withAlpha(0.9f * opacity)
                            : theme.textSecondary.withAlpha(0.6f * opacity);
    if (shells) {
        const auto shell = [&](int side) { // -1, 0 the focused one, 1
            const RowShape mine = shape != RowShape::Mixed ? shape
                : side < 0 ? RowShape::Gb : side > 0 ? RowShape::Nes : RowShape::Cartridge;
            const RowTile own = shape == RowShape::Mixed ? mixedTile(mine) : t;
            const float scale = side == 0 ? t.scaleFocus : t.scaleNear;
            const float w = own.width * scale * k, h = own.height * scale * k;
            const nxui::Rect body{mid.x + side * t.stepFocus * k - w * 0.5f, mid.y - h * 0.5f, w, h};
            const nxui::Color game = switchu::folders::schematicGame(side + 4, opacity);
            const bool fromCover = color == kShellCoverColor && !switchu::tones::s_on; // three games, to see it
            settings::shells::drawShell(ren, body, -side * kCartridgeTurn, mine,
                GlossyIcon::shellColor(mine, switchu::tones::apply(color, static_cast<std::uint64_t>(side + 2)),
                                       switchu::folders::packCustomColor(game)),
                fromCover ? game : side == 0 ? focused : grey, nullptr, opacity);
        };
        for (const int side : {-1, 1, 0}) shell(side);
        return;
    }
    const auto tile = [&](float x, float scale, const nxui::Color& ink) {
        const float half = t.width * scale * 0.5f, h = t.height * scale;
        const float left = std::max(x - half, -kW * 0.5f), right = std::min(x + half, kW * 0.5f);
        if (right > left)
            ren.drawRoundedRect({mid.x + left * k, mid.y - h * 0.5f * k, (right - left) * k, h * k},
                                ink, 22.f * k);
    };
    for (int i = 0; i < 4; ++i)
        for (const float side : {-1.f, 1.f})
            tile(side * (t.stepFocus + i * t.stepSide), i == 0 ? t.scaleNear : t.scaleFar, grey);
    tile(0.f, t.scaleFocus, focused);
}
} // namespace

ThemeShopScreen::Tab themeshop::tabs::CoversTab::build(ThemeShopScreen& screen) {
    using Tab = ThemeShopScreen::Tab;
    using SettingItem = ThemeShopScreen::SettingItem;
    using ItemType = ThemeShopScreen::ItemType;
    namespace shells = settings::shells;
    auto& i18n = nxui::I18n::instance();

    Tab t;
    t.name = i18n.tr("themeshop.options.row_section", "One-row view");
    t.glyph = ThemeShopScreen::TabGlyph::RowView;

    settings::tabs::addSection(t, i18n.tr("page_tools.covers", "Covers"));
    // Flat, or in a shell: two lists of pictures, one choice. Then one for the versions of each that has them.
    const std::size_t shapeIndex = t.items.size();
    std::vector<std::vector<RowShape>> rows{shells::listed(0, kFirstShell, RowShape::Square),
                                            shells::listed(kFirstShell, kRowShapes, RowShape::Square)};
    for (const auto family : kShapeFamilies) rows.emplace_back(family.begin(), family.end());
    const auto addShapes = [&](std::size_t row, int columns, std::string label, std::string description) {
        t.items.push_back(shells::shapeCards(std::move(label), std::move(description), rows[row], columns, screen.m_rowShape,
            [&screen, row](RowShape shape) {
                if (row < 2 && shape == listedShape(screen.m_rowShape)) return; // it keeps its version
                screen.m_rowShape = shape;
                if (screen.m_rowShapeCb) screen.m_rowShapeCb(shape);
            },
            [&screen, row](nxui::Renderer& ren, const nxui::Rect& area, RowShape shape, bool on,
                           const nxui::Theme& theme, float opacity) {
                if (row < 2 && shape == listedShape(screen.m_rowShape)) shape = screen.m_rowShape;
                drawRowCard(ren, area, shape, screen.m_shellColors[static_cast<std::size_t>(shape)], on, theme, opacity);
            }));
    };
    addShapes(0, kFirstShell, i18n.tr("themeshop.options.row_shape", "Cover shape"),
              i18n.tr("themeshop.options.row_shape_desc",
                      "A game without a cover of that shape shows its icon. Per game: hold R over each one."));
    addShapes(1, 4, i18n.tr("game.row_3d", "3D covers"),
              i18n.tr("game.row_3d_desc",
                      "Move them with the right stick."));
    for (std::size_t row = 2; row < rows.size(); ++row) {
        addShapes(row, static_cast<int>(rows[row].size()), i18n.tr("game.shape_version", "Version"),
                  isSwitchCard(rows[row].front())
                      ? i18n.tr("game.card_version_desc", "With the color band, the color you choose goes on it.") : "");
        for (std::size_t i = 0; i < rows[row].size(); ++i) t.items.back().options[i] = shells::versionName(rows[row][i]);
    }
    // Each shape keeps its own.
    ColorPalette::Request color;
    color.title = i18n.tr("game.shell_color", "Color of these covers");
    color.first = shells::shellColorChoices(false);
    color.set = [&screen](int value) {
        screen.m_shellColors[static_cast<std::size_t>(screen.m_rowShape)] = value;
        if (screen.m_shellColorsCb) screen.m_shellColorsCb(screen.m_shellColors);
    };
    color.preview = [&screen](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme, float opacity) {
        drawRowCard(ren, area, screen.m_rowShape, screen.m_shellColors[static_cast<std::size_t>(screen.m_rowShape)],
                    true, theme, opacity);
    };
    const auto syncColor = shells::addColorRow(t, screen,
        i18n.tr("game.shell_color_desc", "From the cover: each one takes the main color of its picture."), std::move(color),
        [&screen]() { return screen.m_shellColors[static_cast<std::size_t>(screen.m_rowShape)]; });

    settings::tabs::addSection(t, i18n.tr("game.row_icons_section", "Logo and side icons"));
    const std::size_t logoIndex = t.items.size();
    {
        SettingItem logo;
        logo.type = ItemType::Toggle;
        logo.label = i18n.tr("settings.steamgriddb.show_logo_line",
                             "Show logo in single-row view");
        logo.description = i18n.tr("settings.steamgriddb.show_logo_line_desc",
            "Logo above the carousel.");
        logo.boolVal = screen.m_steamGridDbShowLogoInDynamicLine;
        logo.anim01 = logo.boolVal ? 1.f : 0.f;
        logo.enabled = screen.m_steamGridDbEnabled;
        logo.onChange = [&screen](SettingItem& self) {
            if (!screen.m_steamGridDbEnabled)
                return;
            screen.m_steamGridDbShowLogoInDynamicLine = self.boolVal;
            if (screen.m_steamGridDbLogoInLineCb)
                screen.m_steamGridDbLogoInLineCb(self.boolVal);
        };
        t.items.push_back(std::move(logo));
    }
    {
        SettingItem low;
        low.type = ItemType::Toggle;
        low.label = i18n.tr("themeshop.options.sides_low", "Lower side covers");
        low.boolVal = screen.m_rowSidesLow;
        low.anim01 = low.boolVal ? 1.f : 0.f;
        low.onChange = [&screen](SettingItem& self) {
            screen.m_rowSidesLow = self.boolVal;
            if (screen.m_rowSidesLowCb) screen.m_rowSidesLowCb(self.boolVal);
        };
        t.items.push_back(std::move(low));
    }
    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.strip_row", "Side icons in the row view");
        it.description = i18n.tr("themeshop.options.strip_row_desc",
            "Held upright they always go under the bar: they do not fit in it.");
        it.type = ItemType::Selector;
        it.options = {i18n.tr("themeshop.options.strip_below", "Under the bar"),
                      i18n.tr("themeshop.options.strip_bar", "In the top bar")};
        it.intVal = static_cast<int>(screen.m_homeStrip.row);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_homeStrip.row = static_cast<switchu::sidebar::StripRow>(std::clamp(self.intVal, 0, 1));
            if (screen.m_homeStripCb) screen.m_homeStripCb(screen.m_homeStrip);
        };
        t.items.push_back(std::move(it));
    }
    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.strip_align", "Side icons alignment");
        it.type = ItemType::Selector;
        it.options = {i18n.tr("themeshop.options.strip_edges", "To the edges"),
                      i18n.tr("themeshop.options.strip_middle", "Centred"),
                      i18n.tr("themeshop.options.strip_center", "To the centre")};
        it.intVal = static_cast<int>(screen.m_homeStrip.align);
        it.extraHeight = 150.f;
        it.drawExtra = [&screen](nxui::Renderer& ren, const nxui::Rect& area,
                                 const nxui::Theme& theme, float opacity) {
            drawStripPreview(ren, area, theme, opacity, screen.m_homeStrip, screen.m_rowShape);
        };
        it.onChange = [&screen](SettingItem& self) {
            screen.m_homeStrip.align = static_cast<switchu::sidebar::StripAlign>(std::clamp(self.intVal, 0, 2));
            if (screen.m_homeStripCb) screen.m_homeStripCb(screen.m_homeStrip);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.icon_contrast", "Adaptive icon contrast");
        it.description = i18n.tr(
            "themeshop.options.icon_contrast_desc",
            "In single-row with a hero, HOME icons match the interface.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_iconContrastAdapt;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_iconContrastAdapt = self.boolVal;
            if (screen.m_iconContrastAdaptCb)
                screen.m_iconContrastAdaptCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    t.onUpdate = [&screen, shapeIndex, rows, syncColor, logoIndex](Tab& tab, TabbedOverlayScreen&) {
        for (std::size_t i = 0; i < rows.size(); ++i)
            shells::syncShapeCards(tab.items[shapeIndex + i], rows[i],
                                   i < 2 ? listedShape(screen.m_rowShape) : screen.m_rowShape);
        for (std::size_t i = 2; i < rows.size(); ++i)
            tab.items[shapeIndex + i].hidden = listedShape(rows[i].front()) != listedShape(screen.m_rowShape);
        syncColor(tab, !isShell(screen.m_rowShape)); // the flat ones have none
        auto& i18n = nxui::I18n::instance();
        auto& logo = tab.items[logoIndex];
        logo.enabled = screen.m_steamGridDbEnabled;
        logo.description = logo.enabled
            ? i18n.tr("settings.steamgriddb.show_logo_line_desc", "The game's logo, above the row.")
            : i18n.tr("settings.steamgriddb.show_logo_line_off",
                      "First turn on the SteamGridDB artwork, in Artwork.");
        auto& low = tab.items[logoIndex + 1]; // the logo lowers them on its own
        low.enabled = !(logo.enabled && screen.m_steamGridDbShowLogoInDynamicLine);
        low.boolVal = screen.m_rowSidesLow || !low.enabled;
        low.description = low.enabled
            ? i18n.tr("themeshop.options.sides_low_desc", "The focused one stands out above the others.")
            : i18n.tr("themeshop.options.sides_low_logo", "Already so with the logo on.");
    };
    t.onUpdate(t, screen);

    return t;
}
