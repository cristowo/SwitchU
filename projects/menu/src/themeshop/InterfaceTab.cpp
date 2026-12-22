#include "ThemeShopTabBuilders.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace {
// The top of HOME in small, with the side buttons where they would go.
void drawStripPreview(nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme,
                      float opacity, const switchu::sidebar::StripSetup& s) {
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

    const float step = sb::kBarTile + sb::kBarGap;
    for (const float x : {sb::kBarMargin, sb::kBarMargin + step, s.rightStart(), s.rightStart() + step})
        box(x, sb::kBarMargin, sb::kBarTile, sb::kBarTile, grey);
    if (s.rotateButton)
        box(s.clockX(), sb::kBarMargin, sb::kBarTile, sb::kBarTile, grey);
    box(s.clockEnd() - sb::kBarClockW, sb::kBarMargin, sb::kBarClockW, sb::kBarTile, grey);

    const float mid = s.canvasW * 0.5f;
    box(mid - 105.f, 196.f, 210.f, kShownH - 196.f, tile);
    for (float x = 125.f; x + 170.f < mid; x += 190.f) {
        box(mid + x, 222.f, 170.f, kShownH - 222.f, tile);
        box(mid - x - 170.f, 222.f, 170.f, kShownH - 222.f, tile);
    }

    const auto place = sb::placeStrip(s);
    for (int i = 0; i < s.left; ++i)
        box(place.leftX + i * (place.size + place.gap), place.y, place.size, place.size, accent);
    for (int i = 0; i < s.right; ++i)
        box(place.rightX + i * (place.size + place.gap), place.y, place.size, place.size, accent);
}
} // namespace

ThemeShopScreen::Tab themeshop::tabs::InterfaceTab::build(ThemeShopScreen& screen) {
    using Tab = ThemeShopScreen::Tab;
    using SettingItem = ThemeShopScreen::SettingItem;
    using ItemType = ThemeShopScreen::ItemType;
    auto& i18n = nxui::I18n::instance();

    Tab t;
    t.name = i18n.tr("themeshop.tabs.interface", "Interface");
    t.glyph = ThemeShopScreen::TabGlyph::Interface;

    {
        SettingItem it;
        const bool ft = screen.m_frameTapLiteEngaged;
        it.label = ft
            ? i18n.tr("themeshop.options.frame_tap_engaged", "Frame Tap Engaged")
            : i18n.tr("themeshop.options.battery_saver", "Battery Saver");
        it.description = ft
            ? i18n.tr("themeshop.options.frame_tap_engaged_desc",
                      "Lite mode is held while Frame Tap is streaming. "
                      "Disconnect the viewer to change Battery Saver.")
            : i18n.tr("themeshop.options.battery_saver_desc",
                      "Lighten HOME memory and GPU use. Also available in Quick Settings.");
        it.type = ItemType::Toggle;
        it.enabled = !ft;
        it.boolVal = screen.m_batterySaver || ft;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            if (screen.m_frameTapLiteEngaged)
                return;
            screen.m_batterySaver = self.boolVal;
            if (screen.m_batterySaverCb) screen.m_batterySaverCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    t.onUpdate = [&screen](Tab& tab, TabbedOverlayScreen&) {
        if (tab.items.empty())
            return;
        if (tab.items.size() > 1)
            tab.items[1].buttonLabel = std::to_string(std::clamp(screen.m_gridColumns, 1, 8))
                + " × " + std::to_string(std::clamp(screen.m_gridRows, 1, 5));
        auto& it = tab.items[0];
        auto& i18n = nxui::I18n::instance();
        const bool ft = screen.m_frameTapLiteEngaged;
        const bool wantOn = screen.m_batterySaver || ft;
        it.enabled = !ft;
        it.boolVal = wantOn;
        it.anim01 = wantOn ? 1.f : 0.f;
        it.label = ft
            ? i18n.tr("themeshop.options.frame_tap_engaged", "Frame Tap Engaged")
            : i18n.tr("themeshop.options.battery_saver", "Battery Saver");
        it.description = ft
            ? i18n.tr("themeshop.options.frame_tap_engaged_desc",
                      "Lite mode is held while Frame Tap is streaming. "
                      "Disconnect the viewer to change Battery Saver.")
            : i18n.tr("themeshop.options.battery_saver_desc",
                      "Lighten HOME memory and GPU use. Also available in Quick Settings.");
    };

    // HOME grid size: the same picker as the page menu (hold +), so both
    // places look and behave alike. Item 1: onUpdate refreshes its label.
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

    // The one-row view's side buttons, with HOME in small under the two rows.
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
            drawStripPreview(ren, area, theme, opacity, screen.m_homeStrip);
        };
        it.onChange = [&screen](SettingItem& self) {
            screen.m_homeStrip.align = static_cast<switchu::sidebar::StripAlign>(std::clamp(self.intVal, 0, 2));
            if (screen.m_homeStripCb) screen.m_homeStripCb(screen.m_homeStrip);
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

    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.theme_icon_override",
                           "Allow themes to replace my icons");
        it.description = i18n.tr(
            "themeshop.options.theme_icon_override_desc",
            "Themes with icons can switch your Icons pack.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_themeIconPackOverride;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_themeIconPackOverride = self.boolVal;
            if (screen.m_themeIconPackOverrideCb)
                screen.m_themeIconPackOverrideCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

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
        it.label = i18n.tr("themeshop.options.auto_theme", "Automatic Theme");
        it.description = screen.m_autoThemeSummary.empty()
            ? i18n.tr("themeshop.options.auto_theme_desc",
                      "Switch between a day theme and a night theme automatically.")
            : screen.m_autoThemeSummary;
        it.type = ItemType::Action;
        it.onChange = [&screen](SettingItem&) {
            if (screen.m_autoThemeOpenCb)
                screen.m_autoThemeOpenCb();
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

    {
        SettingItem it;
        it.label = i18n.tr("settings.display.cursor_motion", "Cursor Movement");
        it.type = ItemType::Selector;
        it.description = i18n.tr(
            "settings.display.cursor_motion_desc",
            "Choose whether the selection cursor slides or teleports with a visual pulse.");
        it.options = {
            i18n.tr("settings.display.cursor_translate", "Translate"),
            i18n.tr("settings.display.cursor_teleport", "Teleport")
        };
        it.intVal = std::clamp(screen.m_cursorMotionMode, 0, 1);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_cursorMotionMode = std::clamp(self.intVal, 0, 1);
            if (screen.m_cursorMotionModeCb)
                screen.m_cursorMotionModeCb(screen.m_cursorMotionMode);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("settings.display.page_transition", "Page Transition");
        it.type = ItemType::Selector;
        it.description = i18n.tr(
            "settings.display.page_transition_desc",
            "How the grid changes when you switch pages.");
        it.options = {
            i18n.tr("settings.display.page_translate", "Translate"),
            i18n.tr("settings.display.anim_pop", "Pop In"),
            i18n.tr("settings.display.anim_fade", "Fade"),
            i18n.tr("settings.display.anim_none", "None"),
            i18n.tr("settings.display.anim_fall", "Fall"),
        };
        it.intVal = std::clamp(screen.m_pageTransitionMode, 0, 4);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_pageTransitionMode = std::clamp(self.intVal, 0, 4);
            if (screen.m_pageTransitionModeCb)
                screen.m_pageTransitionModeCb(screen.m_pageTransitionMode);
        };
        t.items.push_back(std::move(it));
    }

    return t;
}
