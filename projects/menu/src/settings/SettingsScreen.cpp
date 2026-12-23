#include "SettingsScreen.hpp"

SettingsScreen::SettingsScreen()
    : TabbedOverlayScreen(ScreenMode::Settings) {
    m_keepsTab = true;
}