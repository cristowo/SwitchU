#include "ThemeShopScreen.hpp"
#include "ThemeShopTabBuilders.hpp"
#include "settings/tabs/TabBuilders.hpp"
#include "core/DebugLog.hpp"

void ThemeShopScreen::buildTabs() {
    DebugLog::log("[themeshop] buildTabs() start");
    // Replace, don't append — refreshTranslations / rebuild can call this again.
    m_tabs.clear();
    DebugLog::log("[themeshop]   ThemesTab...");
    m_tabs.push_back(themeshop::tabs::InstalledTab::build(*this));
    DebugLog::log("[themeshop]   IconsTab...");
    m_tabs.push_back(themeshop::tabs::IconsTab::build(*this));
    // From here on in CustomizeTab's order.
    m_tabs.push_back(themeshop::tabs::ThemeChangeTab::build(*this));
    m_tabs.push_back(themeshop::tabs::EffectsTab::build(*this));
    m_tabs.push_back(themeshop::tabs::InterfaceTab::build(*this));
    m_tabs.push_back(themeshop::tabs::CoversTab::build(*this));
    m_tabs.push_back(themeshop::tabs::FoldersTab::build(*this));
    m_tabs.push_back(themeshop::tabs::ArtworkTab::build(*this));
    // The fork's own lock screen, not PoloNX's LockScreenTab.
    m_tabs.push_back(settings::tabs::LockTab::build(*m_console));
    DebugLog::log("[themeshop] buildTabs() done (%d tabs)", (int)m_tabs.size());
}
