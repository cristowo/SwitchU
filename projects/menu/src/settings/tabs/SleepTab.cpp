#include "TabBuilders.hpp"
#include "core/Config.hpp"
#include <nxui/core/I18n.hpp>
#include <switch.h>
#include <algorithm>
#include <string>
#include <vector>

SettingsScreen::Tab settings::tabs::SleepTab::build(SettingsScreen& screen) {
    using Tab = SettingsScreen::Tab;
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    Tab t;
    t.name = i18n.tr("settings.tabs.power", "Power");

    const std::vector<std::string> handLabels = {
        i18n.tr("settings.sleep.1min", "1 min"),
        i18n.tr("settings.sleep.3min", "3 min"),
        i18n.tr("settings.sleep.5min", "5 min"),
        i18n.tr("settings.sleep.10min", "10 min"),
        i18n.tr("settings.sleep.30min", "30 min"),
        i18n.tr("settings.sleep.never", "Never")
    };
    const std::vector<std::string> dockLabels = {
        i18n.tr("settings.sleep.1h", "1 hour"),
        i18n.tr("settings.sleep.2h", "2 hours"),
        i18n.tr("settings.sleep.3h", "3 hours"),
        i18n.tr("settings.sleep.6h", "6 hours"),
        i18n.tr("settings.sleep.12h", "12 hours"),
        i18n.tr("settings.sleep.never", "Never")
    };

    SetSysSleepSettings sleep{};
    setsysGetSleepSettings(&sleep);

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
                      "Covers stay. No glass, reflections or movement, and fewer frames while you do nothing. Also in Quick Settings.");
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
    {
        // Only while the saver is on: without it, music follows Settings > Music.
        SettingItem it;
        it.label = i18n.tr("settings.sleep.saver_pauses_music", "Pause Music When Locking");
        it.description = i18n.tr("settings.sleep.saver_pauses_music_desc",
            "With the battery saver on. Turned off, the sources chosen in Music With the Screen Off keep playing, and use more battery.");
        it.type = ItemType::Toggle;
        it.indentLevel = 1;
        it.hidden = !screen.m_batterySaver;
        it.boolVal = screen.m_saverPausesMusic;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_saverPausesMusic = self.boolVal;
            if (screen.m_saverPausesMusicCb) screen.m_saverPausesMusicCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    t.onUpdate = [&screen, batteryIndex](Tab& tab, TabbedOverlayScreen&) {
        auto& it = tab.items[batteryIndex];
        auto& i18n = nxui::I18n::instance();
        const bool ft = screen.m_frameTapLiteEngaged;
        const bool wantOn = screen.m_batterySaver || ft;
        tab.items[batteryIndex + 1].hidden = !screen.m_batterySaver;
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
                      "Covers stay. No glass, reflections or movement, and fewer frames while you do nothing. Also in Quick Settings.");
    };

    t.items.push_back(screen.movedRow(i18n.tr("settings.sleep.lock_screen", "Lock Screen"),
                                      SettingsScreen::kLockTab));

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.auto_sleep", "Auto-Sleep");
        it.type = ItemType::Section;
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.handheld", "Handheld Auto-Sleep"); it.type = ItemType::Selector;
        it.description = i18n.tr("settings.sleep.handheld_desc", "Idle delay before automatic sleep in handheld mode.");
        it.options = handLabels;
        it.intVal = std::clamp((int)sleep.handheld_sleep_plan, 0, 5);
        it.onChange = [](SettingItem& self) {
            SetSysSleepSettings s{};
            setsysGetSleepSettings(&s);
            s.handheld_sleep_plan = std::clamp(self.intVal, 0, 5);
            setsysSetSleepSettings(&s);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.docked", "Docked Auto-Sleep"); it.type = ItemType::Selector;
        it.description = i18n.tr("settings.sleep.docked_desc", "Idle delay before automatic sleep while docked.");
        it.options = dockLabels;
        it.intVal = std::clamp((int)sleep.console_sleep_plan, 0, 5);
        it.onChange = [](SettingItem& self) {
            SetSysSleepSettings s{};
            setsysGetSleepSettings(&s);
            s.console_sleep_plan = std::clamp(self.intVal, 0, 5);
            setsysSetSleepSettings(&s);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.media_sleep", "Sleep While Playing Media"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.sleep.media_sleep_desc", "Allow the console to auto-sleep even during media playback.");
        bool val = (sleep.flags & (1u << 0)) != 0;
        it.boolVal = val;
        it.anim01 = val ? 1.f : 0.f;
        it.onChange = [](SettingItem& self) {
            SetSysSleepSettings s{};
            setsysGetSleepSettings(&s);
            if (self.boolVal)
                s.flags |= (1u << 0);
            else
                s.flags &= ~(1u << 0);
            setsysSetSleepSettings(&s);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.wake_power", "Wake at Power State Change"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.sleep.wake_power_desc", "Wake the console on AC connect or disconnect.");
        bool val = (sleep.flags & (1u << 1)) != 0;
        it.boolVal = val;
        it.anim01 = val ? 1.f : 0.f;
        it.onChange = [](SettingItem& self) {
            SetSysSleepSettings s{};
            setsysGetSleepSettings(&s);
            if (self.boolVal)
                s.flags |= (1u << 1);
            else
                s.flags &= ~(1u << 1);
            setsysSetSleepSettings(&s);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sections.console", "Console");
        it.type = ItemType::Section;
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.sleep_now_title", "Sleep Mode");
        it.buttonLabel = i18n.tr("power.sleep", "Sleep");
        it.type = ItemType::Action;
        it.description = i18n.tr("settings.sleep.sleep_now_desc", "Put the console into sleep mode.");
        it.onChange = [&screen, &i18n](SettingItem&) {
            screen.requestDialog(
                i18n.tr("settings.sleep.sleep_now", "Sleep"),
                i18n.tr("settings.sleep.sleep_confirm", "Put the console into sleep mode?"),
                {
                    { i18n.tr("settings.sleep.sleep_now", "Sleep"), [&screen]() {
                        if (screen.m_sleepCb) screen.m_sleepCb();
                    } },
                    { i18n.tr("button.cancel", "Cancel"), []() {} }
                });
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.reboot_title", "Restart Console");
        it.buttonLabel = i18n.tr("power.reboot", "Reboot");
        it.type = ItemType::Action;
        it.description = i18n.tr("settings.sleep.reboot_desc", "Restart the console.");
        it.onChange = [&screen, &i18n](SettingItem&) {
            screen.requestDialog(
                i18n.tr("settings.sleep.reboot", "Reboot"),
                i18n.tr("settings.sleep.reboot_confirm", "Restart the console?"),
                {
                    { i18n.tr("settings.sleep.reboot", "Reboot"), [&screen]() {
                        if (screen.m_rebootCb) screen.m_rebootCb();
                    } },
                    { i18n.tr("button.cancel", "Cancel"), []() {} }
                });
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.shutdown_title", "Power Off");
        it.buttonLabel = i18n.tr("power.shutdown", "Shutdown");
        it.type = ItemType::Action;
        it.description = i18n.tr("settings.sleep.shutdown_desc", "Completely power off the console.");
        it.onChange = [&screen, &i18n](SettingItem&) {
            screen.requestDialog(
                i18n.tr("settings.sleep.shutdown", "Shutdown"),
                i18n.tr("settings.sleep.shutdown_confirm", "Power off the console?"),
                {
                    { i18n.tr("settings.sleep.shutdown", "Shutdown"), [&screen]() {
                        if (screen.m_shutdownCb) screen.m_shutdownCb();
                    } },
                    { i18n.tr("button.cancel", "Cancel"), []() {} }
                });
        };
        t.items.push_back(std::move(it));
    }

    return t;
}
