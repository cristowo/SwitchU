#pragma once

#include "ThemeShopScreen.hpp"

namespace themeshop::tabs {

class InstalledTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class CommunityTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class IconsTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class ThemeChangeTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class InterfaceTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class CoversTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class FoldersTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class EffectsTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};

class ArtworkTab {
public:
    static ThemeShopScreen::Tab build(ThemeShopScreen& screen);
};


} // namespace themeshop::tabs
