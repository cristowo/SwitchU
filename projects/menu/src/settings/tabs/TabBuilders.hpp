#pragma once

#include "../SettingsScreen.hpp"
#include <string>
#include <vector>
#include <cstdint>

// Also used by the game options (StorageTab.cpp).
std::string formatBytes(std::uint64_t bytes);
std::uint64_t queryApplicationSize(std::uint64_t titleId);
bool queryStorageSize(NcmStorageId storageId, std::uint64_t& total, std::uint64_t& freeSpace);

namespace settings::tabs {

// A titled group: the rows added after it share one box.
inline void addSection(SettingsScreen::Tab& tab, std::string title) {
    SettingsScreen::SettingItem it;
    it.label = std::move(title);
    it.type = SettingsScreen::ItemType::Section;
    tab.items.push_back(std::move(it));
}

void addSourceSelector(SettingsScreen::Tab& tab, const std::string& label,
                       const std::string& desc, int& sources, SettingsScreen::IntCb& callback);

// The same switch with the music's rows and with the lock screen's.
void addTurntableRow(SettingsScreen::Tab& tab, bool& on, SettingsScreen::BoolCb& callback);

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

class MusicTab {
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

// Shown in Customize (themeshop/), not in Settings.
class LockTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);

private:
    static void fillPictures(SettingsScreen& screen, SettingsScreen::SettingItem& item);
};

class HomeRows {
public:
    static void addGlass(SettingsScreen::Tab& tab, SettingsScreen& screen);
    static std::size_t addOrientation(SettingsScreen::Tab& tab, SettingsScreen& screen);
    static void syncOrientation(SettingsScreen::Tab& tab, std::size_t firstCycle,
                                const SettingsScreen& screen);
};

class StorageTab {
public:
    static SettingsScreen::Tab build(SettingsScreen& screen);
};

// The end of the System tab.
void addAbout(SettingsScreen::Tab& tab);

}
