#pragma once

#include "../SettingsScreen.hpp"
#include <string>
#include <vector>
#include <cstdint>

// Also used by the game options (StorageTab.cpp).
std::string formatBytes(std::uint64_t bytes);
std::uint64_t queryApplicationSize(std::uint64_t titleId);

namespace settings::tabs {

// A titled group: the rows added after it share one box.
inline void addSection(SettingsScreen::Tab& tab, std::string title) {
    SettingsScreen::SettingItem it;
    it.label = std::move(title);
    it.type = SettingsScreen::ItemType::Section;
    tab.items.push_back(std::move(it));
}

class SystemTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);

private:
    static void setToggleByLabel(SettingsScreen& screen, const std::string& label, bool enabled);
    static void disableAllClockSync(SettingsScreen& screen);
    static bool anyClockSyncEnabled(const SettingsScreen& screen);
    static void openManualDateTimeEditor(SettingsScreen& screen);
    static void refreshTimezoneRowDescription(SettingsScreen& screen, const std::string& zoneName);
    static void beginTimezoneChange(SettingsScreen& screen,
                                    const std::string& filter = std::string());
};

class AccessibilityTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class AudioTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class DisplayTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class InternetTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class SteamGridDbTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class ControllersTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class BluetoothTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class SleepTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class StorageTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

class AboutTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

}
