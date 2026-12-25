#include "ThemeShopTabBuilders.hpp"
#include "settings/tabs/TabBuilders.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>

ThemeShopScreen::Tab themeshop::tabs::EffectsTab::build(ThemeShopScreen& screen) {
    using Tab = ThemeShopScreen::Tab;
    using SettingItem = ThemeShopScreen::SettingItem;
    using ItemType = ThemeShopScreen::ItemType;
    auto& i18n = nxui::I18n::instance();

    Tab t;
    t.name = i18n.tr("themeshop.tabs.effects", "Effects");
    t.glyph = ThemeShopScreen::TabGlyph::Effects;

    settings::tabs::addSection(t, i18n.tr("themeshop.options.motion_section", "Movement"));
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

    {
        SettingItem it;
        it.label = i18n.tr("settings.display.endless", "Endless scrolling");
        it.description = i18n.tr("settings.display.endless_desc",
                                 "After the last page or game comes the first, and the other way round.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_endlessScroll;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_endlessScroll = self.boolVal;
            if (screen.m_endlessScrollCb) screen.m_endlessScrollCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    settings::tabs::addSection(t, i18n.tr("themeshop.options.performance_section", "Performance"));
    settings::tabs::HomeRows::addGlass(t, *screen.m_console);
    const std::size_t batteryIndex = t.items.size();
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
                      "Icons only, no reflections on games, nothing moves by itself and fewer frames while you do nothing. Also in Quick Settings.");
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

    t.onUpdate = [&screen, batteryIndex](Tab& tab, TabbedOverlayScreen&) {
        auto& it = tab.items[batteryIndex];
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
                      "Icons only, no reflections on games, nothing moves by itself and fewer frames while you do nothing. Also in Quick Settings.");
    };

    return t;
}
