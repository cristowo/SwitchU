#include "ThemeShopTabBuilders.hpp"
#include "settings/ShellRows.hpp"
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
    addSection(i18n.tr("page_tools.view", "View"));
    {
        SettingItem it = settings::shells::homeViewsRow(
            i18n.tr("themeshop.options.views_desc",
                    "Changing the view goes only through the ticked ones. At least one stays."),
            screen.m_hiddenViews, true, [&screen](unsigned hidden) {
                screen.m_hiddenViews = hidden;
                if (screen.m_hiddenViewsCb) screen.m_hiddenViewsCb(hidden);
            });
        it.label = i18n.tr("themeshop.options.views", "Views in use");
        it.onChange = [apply = std::move(it.onChange), last = it.intVal](SettingItem& self) mutable {
            if (self.intVal == 0) { // the last one ticked stays
                self.intVal = last;
                return;
            }
            last = self.intVal;
            apply(self);
        };
        t.items.push_back(std::move(it));
    }
    addSection(i18n.tr("page_tools.view_grid", "Grid"));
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

    addSection(i18n.tr("themeshop.options.both_section", "In every view"));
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

    addSection(i18n.tr("launch.section", "When a game starts"));
    {
        // One of a list, whichever its type: what it is called, and what choosing it does.
        const auto addChoice = [&](std::string label, std::string description, auto all, auto now, auto nameOf, auto choose) {
            SettingItem it;
            it.type = ItemType::Selector;
            it.label = std::move(label);
            it.description = std::move(description);
            for (const auto each : all) {
                if (each == now) it.intVal = static_cast<int>(it.options.size());
                it.options.push_back(nameOf(each));
            }
            it.onChange = [all, choose, &screen](SettingItem& self) {
                choose(all[static_cast<std::size_t>(std::clamp(self.intVal, 0, static_cast<int>(all.size()) - 1))]);
                if (screen.m_launchCb) screen.m_launchCb();
            };
            t.items.push_back(std::move(it));
        };
        const auto random = [&i18n]() { return i18n.tr("launch.random", "At random"); };
        const auto addMotions = [&](LaunchKind kind, std::string label, std::string description) {
            const auto index = static_cast<std::size_t>(kind);
            addChoice(std::move(label), std::move(description), launchMotionsOf(kind), screen.m_launchMotions[index],
                [&, kind](LaunchMotion motion) {
                    switch (motion) {
                    case LaunchMotion::Fall:   return i18n.tr("launch.fall", "Spins and falls");
                    case LaunchMotion::Click:  return i18n.tr("launch.spin_click", "Spins and clicks in");
                    case LaunchMotion::Open:   return i18n.tr("launch.open", "Opens, and out comes what it has");
                    case LaunchMotion::Enter:  return i18n.tr("launch.enter", "Into the box");
                    case LaunchMotion::Roll:   return i18n.tr("launch.roll", "Rolls away");
                    case LaunchMotion::Hole:   return i18n.tr("launch.hole", "Through its hole");
                    case LaunchMotion::Random: return random();
                    case LaunchMotion::Middle: break;
                    }
                    return kind == LaunchKind::Card ? i18n.tr("launch.click", "To the middle and clicks in")
                        : kind == LaunchKind::Box ? i18n.tr("launch.zoom", "Zoom")
                                                  : i18n.tr("launch.spin", "Spins in the middle");
                },
                [&screen, index](LaunchMotion motion) { screen.m_launchMotions[index] = motion; });
        };
        addMotions(LaunchKind::Card, i18n.tr("launch.cards", "Cartridges"),
                   i18n.tr("launch.cards_desc", "Of the games that HOME shows as a cartridge or a card."));
        addMotions(LaunchKind::Box, i18n.tr("launch.boxes", "Boxes"),
                   i18n.tr("launch.boxes_desc",
                           "When it opens, what it has inside does what you chose in Cartridges or Discs. "
                           "Which of the two it is: each game's options (+), Artwork."));
        addMotions(LaunchKind::Disc, i18n.tr("launch.discs", "Discs"), "");
        addChoice(i18n.tr("launch.close", "How the screen closes"),
                  i18n.tr("launch.close_desc", "\"Into the box\" and \"Through its hole\" have their own ending."),
                  std::span<const LaunchClose>(kLaunchCloses), screen.m_launchClose,
                  [&](LaunchClose close) {
                      return close == LaunchClose::Circle ? i18n.tr("launch.circle", "In a circle")
                          : close == LaunchClose::Fade ? i18n.tr("launch.fade", "Fading") : random();
                  },
                  [&screen](LaunchClose close) { screen.m_launchClose = close; });
    }

    addSection(i18n.tr("settings.sections.orientation", "HOME orientation"));
    const std::size_t firstCycle = settings::tabs::HomeRows::addOrientation(t, *screen.m_console);

    t.onUpdate = [&screen, firstCycle](Tab& tab, TabbedOverlayScreen&) {
        settings::tabs::HomeRows::syncOrientation(tab, firstCycle, *screen.m_console);
    };

    return t;
}
