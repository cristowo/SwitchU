#include "ThemeShopScreen.hpp"
#include "ThemeShopTabBuilders.hpp"
#include "core/DebugLog.hpp"

void ThemeShopScreen::buildTabs() {
    DebugLog::log("[themeshop] buildTabs() start");
    // Replace, don't append — refreshTranslations / rebuild can call this again.
    m_tabs.clear();
    DebugLog::log("[themeshop]   ThemesTab...");
    m_tabs.push_back(themeshop::tabs::InstalledTab::build(*this));
    DebugLog::log("[themeshop]   IconsTab...");
    m_tabs.push_back(themeshop::tabs::IconsTab::build(*this));
    DebugLog::log("[themeshop]   SoundsTab...");
    m_tabs.push_back(themeshop::tabs::SoundsTab::build(*this));
    DebugLog::log("[themeshop]   InterfaceTab...");
    m_tabs.push_back(themeshop::tabs::InterfaceTab::build(*this));
    DebugLog::log("[themeshop]   ArtworkTab...");
    m_tabs.push_back(themeshop::tabs::ArtworkTab::build(*this));
    // (PoloNX's Lock Screen tab is left out: the fork keeps its own lock screen,
    // set up in Settings.)
    DebugLog::log("[themeshop] buildTabs() done (%d tabs)", (int)m_tabs.size());
}
