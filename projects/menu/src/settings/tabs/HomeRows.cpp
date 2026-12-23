#include "TabBuilders.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>

// Rows of HOME that Customize shows; the values stay here, in the Settings screen.

void settings::tabs::HomeRows::addGlass(SettingsScreen::Tab& t, SettingsScreen& screen) {
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    {
        SettingItem it; it.label = i18n.tr("settings.display.glass", "Glass Effects"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.display.glass_desc",
            "Turn off for plain frosted panels and a steadier frame rate.");
        it.boolVal = screen.m_glassEffects;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_glassEffects = self.boolVal;
            if (screen.m_glassEffectsCb)
                screen.m_glassEffectsCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }
}

// Returns the first of the four rows that syncOrientation keeps up to date.
std::size_t settings::tabs::HomeRows::addOrientation(SettingsScreen::Tab& t, SettingsScreen& screen) {
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    {
        SettingItem it;
        it.label = i18n.tr("settings.display.orientation", "HOME Orientation");
        it.description = i18n.tr("settings.display.orientation_desc",
            "Rotate the HOME menu. Useful for TATE or Flip-Grip setups.");
        it.type = ItemType::Selector;
        it.options = {
            i18n.tr("settings.display.cycle_landscape", "Landscape"),
            i18n.tr("settings.display.cycle_rot90", "Portrait (90°)"),
            i18n.tr("settings.display.cycle_rot180", "Landscape Flipped (180°)"),
            i18n.tr("settings.display.cycle_rot270", "Portrait Flipped (270°)"),
        };
        it.intVal = std::clamp(static_cast<int>(screen.m_homeOrientation), 0, 3);
        it.onChange = [&screen](SettingItem& self) {
            const auto orient = static_cast<HomeOrientation>(
                std::clamp(self.intVal, 0, 3));
            if (orient == screen.m_homeOrientation)
                return;
            screen.m_homeOrientation = orient;
            screen.m_homeOrientationCycle = sanitizeHomeOrientationCycle(
                screen.m_homeOrientationCycle,
                screen.m_homeOrientation,
                screen.m_homeOrientationButton);
            if (screen.m_homeOrientationCb)
                screen.m_homeOrientationCb(orient);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("settings.display.orientation_button", "HOME Orientation Button");
        it.description = i18n.tr("settings.display.orientation_button_desc",
            "Cycle orientation button next to Change View on HOME.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_homeOrientationButton;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_homeOrientationButton = self.boolVal;
            screen.m_homeOrientationCycle = sanitizeHomeOrientationCycle(
                screen.m_homeOrientationCycle,
                screen.m_homeOrientation,
                screen.m_homeOrientationButton);
            if (screen.m_homeOrientationButtonCb)
                screen.m_homeOrientationButtonCb(self.boolVal);
            // No rebuild: indented cycle rows stay put and onUpdate enables them
            // (same pattern as SteamGridDB artwork children).
        };
        t.items.push_back(std::move(it));
    }

    auto addCycleToggle = [&](HomeOrientation orient, const char* key,
                              const char* fallback) {
        SettingItem it;
        it.label = i18n.tr(key, fallback);
        it.type = ItemType::Toggle;
        it.indentLevel = 1;
        it.enabled = screen.m_homeOrientationButton;
        const bool on = homeOrientationCycleIncludes(
            screen.m_homeOrientationCycle, orient);
        it.boolVal = on;
        it.anim01 = on ? 1.f : 0.f;
        it.onChange = [&screen, orient](SettingItem& self) {
            if (!screen.m_homeOrientationButton)
                return;
            std::uint8_t mask = screen.m_homeOrientationCycle;
            const std::uint8_t bit = homeOrientationBit(orient);
            if (self.boolVal)
                mask |= bit;
            else
                mask = static_cast<std::uint8_t>(mask & ~bit);
            mask = sanitizeHomeOrientationCycle(
                mask, screen.m_homeOrientation, true);
            screen.m_homeOrientationCycle = mask;
            // Reflect sanitize forcing bits back on.
            self.boolVal = homeOrientationCycleIncludes(mask, orient);
            self.anim01 = self.boolVal ? 1.f : 0.f;
            if (screen.m_homeOrientationCycleCb)
                screen.m_homeOrientationCycleCb(mask);
        };
        t.items.push_back(std::move(it));
    };

    // Cycle children sit directly under HOME Orientation Button.
    const std::size_t firstCycle = t.items.size();
    addCycleToggle(HomeOrientation::Landscape0,
                   "settings.display.cycle_landscape", "Landscape");
    addCycleToggle(HomeOrientation::Rot90,
                   "settings.display.cycle_rot90", "Portrait (90°)");
    addCycleToggle(HomeOrientation::Rot180,
                   "settings.display.cycle_rot180", "Landscape Flipped (180°)");
    addCycleToggle(HomeOrientation::Rot270,
                   "settings.display.cycle_rot270", "Portrait Flipped (270°)");

    {
        SettingItem it;
        it.label = i18n.tr("settings.display.separate_portrait_layout",
                           "Separate Portrait Layout");
        it.description = i18n.tr(
            "settings.display.separate_portrait_layout_desc",
            "Organize HOME tiles independently in portrait.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_separatePortraitLayout;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_separatePortraitLayout = self.boolVal;
            if (screen.m_separatePortraitLayoutCb)
                screen.m_separatePortraitLayoutCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }
    return firstCycle;
}

// The rows under the orientation button follow it: no rebuild, so scroll and
// focus stay put.
void settings::tabs::HomeRows::syncOrientation(SettingsScreen::Tab& tab, std::size_t firstCycle,
                                               const SettingsScreen& screen) {
    for (std::size_t i = 0; i < 4; ++i) {
        auto& row = tab.items[firstCycle + i];
        row.enabled = screen.m_homeOrientationButton;
        row.boolVal = homeOrientationCycleIncludes(
            screen.m_homeOrientationCycle, static_cast<HomeOrientation>(static_cast<int>(i)));
        row.anim01 = row.boolVal ? 1.f : 0.f;
    }
}
