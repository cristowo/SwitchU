#include "ThemeShopTabBuilders.hpp"
#include "settings/tabs/TabBuilders.hpp"
#include "widgets/GlossyIcon.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <bit>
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

// The one-row view with covers of that shape, all to the same scale.
void drawRowCard(nxui::Renderer& ren, const nxui::Rect& area, RowShape shape, bool on,
                 const nxui::Theme& theme, float opacity) {
    constexpr float kW = 1280.f, kH = 470.f; // the tallest cover fits
    const float k = std::min(area.width / kW, area.height / kH);
    const nxui::Vec2 mid = area.center();
    const RowTile t = rowTile(shape);
    const auto tile = [&](float x, float scale, const nxui::Color& color) {
        const float half = t.width * scale * 0.5f, h = t.height * scale;
        if (shape == RowShape::Cartridge) { // turned, with its label
            if (std::abs(x) + half > kW * 0.5f) return;
            const nxui::Rect body{mid.x + (x - half) * k, mid.y - h * 0.5f * k, half * 2.f * k, h * k};
            const float turn = x == 0.f ? 0.f : std::copysign(kCartridgeTurn, -x);
            ren.beginTilt({body.center(), {turn, 0.f}});
            ren.drawTiltSides(body, 22.f * k, body.width * kCartridgeDepth, color.withAlpha(color.a * 0.6f));
            ren.drawRoundedRect(body, color, 22.f * k);
            ren.drawRoundedRect(GlossyIcon::cartridgeLabel(body),
                                theme.background.withAlpha(0.35f * opacity), 14.f * k);
            ren.endTilt();
            return;
        }
        const float left = std::max(x - half, -kW * 0.5f), right = std::min(x + half, kW * 0.5f);
        if (right > left)
            ren.drawRoundedRect({mid.x + left * k, mid.y - h * 0.5f * k, (right - left) * k, h * k},
                                color, 22.f * k);
    };
    const auto grey = theme.textSecondary.withAlpha(0.26f * opacity);
    for (int i = 0; i < 4; ++i)
        for (const float side : {-1.f, 1.f})
            tile(side * (t.stepFocus + i * t.stepSide), i == 0 ? t.scaleNear : t.scaleFar, grey);
    tile(0.f, t.scaleFocus, on ? theme.cursorNormal.withAlpha(0.9f * opacity)
                               : theme.textSecondary.withAlpha(0.6f * opacity));
}
} // namespace

ThemeShopScreen::Tab themeshop::tabs::InterfaceTab::build(ThemeShopScreen& screen) {
    using Tab = ThemeShopScreen::Tab;
    using SettingItem = ThemeShopScreen::SettingItem;
    using ItemType = ThemeShopScreen::ItemType;
    auto& i18n = nxui::I18n::instance();

    Tab t;
    t.name = i18n.tr("page_tools.home", "HOME menu");
    t.glyph = ThemeShopScreen::TabGlyph::Interface;

    const auto addSection = [&t](std::string title) {
        SettingItem it;
        it.type = ItemType::Section;
        it.label = std::move(title);
        t.items.push_back(std::move(it));
    };
    addSection(i18n.tr("page_tools.view_grid", "Grid"));
    const std::size_t gridIndex = t.items.size();
    // HOME grid size: the same picker as HOME's menu (+), so both
    // places look and behave alike.
    {
        SettingItem it;
        it.label = i18n.tr("page_tools.grid", "Grid size");
        it.description = i18n.tr("themeshop.options.grid_desc",
            "Columns and rows of HOME. Each size keeps its own order.");
        it.type = ItemType::Action;
        it.buttonLabel = std::to_string(std::clamp(screen.m_gridColumns, 1, 8))
            + " × " + std::to_string(std::clamp(screen.m_gridRows, 1, 5));
        it.onChange = [&screen](SettingItem&) {
            if (screen.m_gridPickerOpenCb)
                screen.m_gridPickerOpenCb();
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("settings.display.page_arrows", "Page arrows");
        it.description = i18n.tr("settings.display.page_arrows_desc",
            "Show the arrows beside HOME pages. ZL/ZR still turn pages.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_showPageArrows;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_showPageArrows = self.boolVal;
            if (screen.m_showPageArrowsCb)
                screen.m_showPageArrowsCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.sort_large_tiles", "Sort Large Tiles Too");
        it.description = i18n.tr("themeshop.options.sort_large_tiles_desc",
                                 "A-Z and Recent also move applications that use a larger tile size.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_sortLargeTiles;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_sortLargeTiles = self.boolVal;
            if (screen.m_sortLargeTilesCb) screen.m_sortLargeTilesCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    // Its covers, its logo and its side buttons, with HOME in small.
    addSection(i18n.tr("themeshop.options.row_section", "One-row view"));
    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.row_shape", "Cover shape");
        it.description = i18n.tr("themeshop.options.row_shape_desc",
            "A game without a cover of that shape shows its icon.");
        it.type = ItemType::Toggle;
        it.options = {i18n.tr("game.tile_square", "Square"), i18n.tr("game.tile_tall", "Tall"),
                      i18n.tr("game.tile_wide", "Wide"),
                      i18n.tr("game.tile_cartridge", "Cartridge")};
        it.checkGlyphs.resize(it.options.size()); // their pictures instead
        it.drawCard = [](nxui::Renderer& ren, const nxui::Rect& area, int index, bool on,
                         const nxui::Theme& theme, float opacity) {
            drawRowCard(ren, area, static_cast<RowShape>(index), on, theme, opacity);
        };
        it.extraHeight = 160.f;
        it.intVal = 1 << static_cast<int>(screen.m_rowShape);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_rowShape = static_cast<RowShape>(std::countr_zero(static_cast<unsigned>(self.intVal)));
            if (screen.m_rowShapeCb) screen.m_rowShapeCb(screen.m_rowShape);
        };
        t.items.push_back(std::move(it));
    }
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

    addSection(i18n.tr("themeshop.options.both_section", "In both views"));
    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.action_hints", "Action Hints");
        it.description = i18n.tr("themeshop.options.action_hints_desc",
                                 "Choose how contextual controls appear in the bottom-right corner.");
        it.type = ItemType::Selector;
        it.options = {
            i18n.tr("themeshop.options.hint_panel", "Panel"),
            i18n.tr("themeshop.options.hint_capsules", "Capsules")
        };
        it.intVal = std::clamp(screen.m_actionHintStyle, 0, 1);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_actionHintStyle = std::clamp(self.intVal, 0, 1);
            if (screen.m_actionHintStyleCb)
                screen.m_actionHintStyleCb(screen.m_actionHintStyle);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.gift_wrap", "Gift wrap new installs");
        it.description = i18n.tr(
            "themeshop.options.gift_wrap_desc",
            "New software appears as a gift on HOME.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_giftWrapNewInstalls;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_giftWrapNewInstalls = self.boolVal;
            if (screen.m_giftWrapNewInstallsCb)
                screen.m_giftWrapNewInstallsCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    addSection(i18n.tr("settings.sections.orientation", "HOME orientation"));
    const std::size_t firstCycle = settings::tabs::HomeRows::addOrientation(t, *screen.m_console);

    t.onUpdate = [&screen, gridIndex, logoIndex, firstCycle](Tab& tab, TabbedOverlayScreen&) {
        settings::tabs::HomeRows::syncOrientation(tab, firstCycle, *screen.m_console);
        tab.items[gridIndex].buttonLabel = std::to_string(std::clamp(screen.m_gridColumns, 1, 8))
            + " × " + std::to_string(std::clamp(screen.m_gridRows, 1, 5));
        auto& i18n = nxui::I18n::instance();
        auto& logo = tab.items[logoIndex];
        logo.enabled = screen.m_steamGridDbEnabled;
        logo.description = logo.enabled
            ? i18n.tr("settings.steamgriddb.show_logo_line_desc", "The game's logo, above the row.")
            : i18n.tr("settings.steamgriddb.show_logo_line_off",
                      "First turn on the SteamGridDB artwork, in Artwork.");
    };

    return t;
}
