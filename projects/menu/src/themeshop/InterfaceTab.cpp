#include "ThemeShopTabBuilders.hpp"
#include "settings/tabs/TabBuilders.hpp"
#include "widgets/ThemeTone.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>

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
    const auto gridSize = [&screen]() {
        return std::to_string(screen.m_gridColumns) + " × " + std::to_string(screen.m_gridRows)
            + (screen.m_gridOfCartridges
               ? " · " + nxui::I18n::instance().tr("game.view_cartridges", "Shelf") : std::string());
    };
    // HOME grid size: the same picker as HOME's menu (+), so both
    // places look and behave alike.
    {
        SettingItem it;
        it.label = i18n.tr("page_tools.grid", "Grid size");
        it.description = i18n.tr("themeshop.options.grid_desc",
            "Columns and rows of HOME. Each size keeps its own order.");
        it.type = ItemType::Action;
        it.buttonLabel = gridSize();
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

    addSection(i18n.tr("themeshop.options.both_section", "In both views"));
    {
        SettingItem it;
        it.label = i18n.tr("themeshop.options.theme_colors", "Theme colors");
        it.description = i18n.tr("themeshop.options.theme_colors_desc",
            "Covers, folders and frames take the theme's color, each a little different. Yours come back when off.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_themeColors;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.extraHeight = 46.f;
        it.drawExtra = [](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme, float opacity) {
            const float side = std::min(34.f, area.height);
            for (int i = 0; i < 8; ++i) {
                const int tone = switchu::tones::toneOf(switchu::tones::s_accent, static_cast<std::uint64_t>(i));
                ColorPalette::drawSwatch(ren, {area.x + (side + 10.f) * static_cast<float>(i), area.y, side, side},
                                         switchu::folders::colorForIndex(tone), false, &theme,
                                         opacity * (switchu::tones::s_on ? 1.f : 0.45f));
            }
        };
        it.onChange = [&screen](SettingItem& self) {
            screen.m_themeColors = self.boolVal;
            if (screen.m_themeColorsCb) screen.m_themeColorsCb(self.boolVal);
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

    t.onUpdate = [&screen, gridSize, gridIndex, firstCycle](Tab& tab, TabbedOverlayScreen&) {
        settings::tabs::HomeRows::syncOrientation(tab, firstCycle, *screen.m_console);
        tab.items[gridIndex].buttonLabel = gridSize();
    };

    return t;
}
